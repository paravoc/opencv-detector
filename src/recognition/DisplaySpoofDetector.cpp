#include "DisplaySpoofDetector.h"

#include <algorithm>
#include <cmath>
#include <opencv2/imgproc.hpp>
#include <vector>

namespace diploma::recognition {
namespace {

constexpr double kMinimumCarrierAreaRatio = 1.7;
constexpr double kMaximumCarrierAreaRatio = 180.0;
constexpr double kMinimumCarrierAspect = 1.05;
constexpr double kMaximumCarrierAspect = 7.0;
constexpr double kEdgePairMinimumDensity = 0.045;
constexpr double kDarkPixelThreshold = 105.0;
constexpr double kBrightPixelThreshold = 165.0;
constexpr double kMinimumDarkBandRatio = 0.30;
constexpr double kMinimumBrightPanelRatio = 0.42;

cv::Rect clampRect(const cv::Rect& rect, const cv::Size& bounds) {
    const int x1 = std::clamp(rect.x, 0, std::max(0, bounds.width - 1));
    const int y1 = std::clamp(rect.y, 0, std::max(0, bounds.height - 1));
    const int x2 = std::clamp(rect.x + rect.width, 0, bounds.width);
    const int y2 = std::clamp(rect.y + rect.height, 0, bounds.height);
    return {x1, y1, std::max(0, x2 - x1), std::max(0, y2 - y1)};
}

cv::Rect scaleRectAroundCenter(const cv::Rect& rect, double scale, const cv::Size& bounds) {
    const double centerX = static_cast<double>(rect.x) + static_cast<double>(rect.width) / 2.0;
    const double centerY = static_cast<double>(rect.y) + static_cast<double>(rect.height) / 2.0;
    const double width = static_cast<double>(rect.width) * scale;
    const double height = static_cast<double>(rect.height) * scale;
    return clampRect(
        cv::Rect{
            static_cast<int>(std::lround(centerX - width / 2.0)),
            static_cast<int>(std::lround(centerY - height / 2.0)),
            static_cast<int>(std::lround(width)),
            static_cast<int>(std::lround(height))},
        bounds);
}

cv::Rect translateRect(const cv::Rect& rect, const cv::Point& offset) {
    return {rect.x - offset.x, rect.y - offset.y, rect.width, rect.height};
}

double overlapRatioToFace(const cv::Rect& faceBox, const cv::Rect& candidate) {
    const auto intersection = faceBox & candidate;
    if (faceBox.area() <= 0 || intersection.area() <= 0) {
        return 0.0;
    }

    return static_cast<double>(intersection.area()) / static_cast<double>(faceBox.area());
}

double darkRatio(const cv::Mat& gray, const cv::Rect& rect) {
    const auto boundedRect = clampRect(rect, gray.size());
    if (boundedRect.area() <= 0) {
        return 0.0;
    }

    cv::Mat mask;
    cv::threshold(gray(boundedRect), mask, kDarkPixelThreshold, 255.0, cv::THRESH_BINARY_INV);
    return static_cast<double>(cv::countNonZero(mask)) / static_cast<double>(boundedRect.area());
}

double scoreCarrierRectangle(
    const cv::Rect& rectangle,
    double contourArea,
    const cv::Rect& localFaceBox,
    const cv::Point& faceCenter) {
    const double faceArea = static_cast<double>(localFaceBox.area());
    const double rectangleArea = static_cast<double>(rectangle.area());
    if (faceArea <= 0.0 || rectangleArea <= 0.0) {
        return 0.0;
    }

    const bool containsCenter = rectangle.contains(faceCenter);
    const double overlap = overlapRatioToFace(localFaceBox, rectangle);
    if (!containsCenter && overlap < 0.35) {
        return 0.0;
    }

    const double areaRatio = rectangleArea / faceArea;
    if (areaRatio < kMinimumCarrierAreaRatio || areaRatio > kMaximumCarrierAreaRatio) {
        return 0.0;
    }

    const double aspectRatio =
        static_cast<double>(std::max(rectangle.width, rectangle.height))
        / static_cast<double>(std::max(1, std::min(rectangle.width, rectangle.height)));
    if (aspectRatio < kMinimumCarrierAspect || aspectRatio > kMaximumCarrierAspect) {
        return 0.0;
    }

    const double rectangularity = std::clamp(contourArea / rectangleArea, 0.0, 1.0);
    const double areaScore = std::clamp((areaRatio - kMinimumCarrierAreaRatio) / 7.0, 0.0, 1.0);
    const double aspectScore = std::clamp((aspectRatio - 1.0) / 2.2, 0.0, 1.0);
    const double containmentScore = containsCenter ? 0.22 : overlap * 0.22;
    return std::clamp(
        containmentScore + rectangularity * 0.38 + areaScore * 0.25 + aspectScore * 0.15,
        0.0,
        1.0);
}

double contourRectangleScore(const cv::Mat& binary, const cv::Rect& localFaceBox) {
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(binary, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    const cv::Point faceCenter{
        localFaceBox.x + localFaceBox.width / 2,
        localFaceBox.y + localFaceBox.height / 2};

    double bestScore = 0.0;
    for (const auto& contour : contours) {
        const double contourArea = cv::contourArea(contour);
        if (contourArea <= static_cast<double>(localFaceBox.area()) * 0.6) {
            continue;
        }

        std::vector<cv::Point> polygon;
        cv::approxPolyDP(contour, polygon, cv::arcLength(contour, true) * 0.025, true);
        const double shapeBonus = polygon.size() >= 4 && polygon.size() <= 10 ? 0.12 : 0.0;
        const auto rectangle = cv::boundingRect(contour);
        bestScore = std::max(
            bestScore,
            std::min(1.0, scoreCarrierRectangle(rectangle, contourArea, localFaceBox, faceCenter) + shapeBonus));
    }

    return bestScore;
}

double edgePairScore(const cv::Mat& edges, const cv::Rect& localFaceBox) {
    const cv::Rect band = clampRect(
        cv::Rect{
            localFaceBox.x - localFaceBox.width * 3,
            localFaceBox.y - localFaceBox.height * 2,
            localFaceBox.width * 7,
            localFaceBox.height * 5},
        edges.size());
    if (band.area() <= localFaceBox.area()) {
        return 0.0;
    }

    const int localLeft = std::clamp(localFaceBox.x - band.x, 0, band.width - 1);
    const int localRight = std::clamp(localFaceBox.x + localFaceBox.width - band.x, 0, band.width - 1);
    const int localTop = std::clamp(localFaceBox.y - band.y, 0, band.height - 1);
    const int localBottom = std::clamp(localFaceBox.y + localFaceBox.height - band.y, 0, band.height - 1);
    const int xGap = std::max(5, localFaceBox.width / 10);
    const int yGap = std::max(5, localFaceBox.height / 10);

    double leftDensity = 0.0;
    double rightDensity = 0.0;
    for (int column = 0; column < band.width; ++column) {
        const cv::Rect columnRect{band.x + column, band.y, 1, band.height};
        const double density =
            static_cast<double>(cv::countNonZero(edges(columnRect))) / static_cast<double>(band.height);
        if (column < localLeft - xGap) {
            leftDensity = std::max(leftDensity, density);
        } else if (column > localRight + xGap) {
            rightDensity = std::max(rightDensity, density);
        }
    }

    double topDensity = 0.0;
    double bottomDensity = 0.0;
    for (int row = 0; row < band.height; ++row) {
        const cv::Rect rowRect{band.x, band.y + row, band.width, 1};
        const double density =
            static_cast<double>(cv::countNonZero(edges(rowRect))) / static_cast<double>(band.width);
        if (row < localTop - yGap) {
            topDensity = std::max(topDensity, density);
        } else if (row > localBottom + yGap) {
            bottomDensity = std::max(bottomDensity, density);
        }
    }

    const double verticalPair = std::min(leftDensity, rightDensity);
    const double horizontalPair = std::min(topDensity, bottomDensity);
    const double bestPair = std::max(verticalPair, horizontalPair);
    if (bestPair < kEdgePairMinimumDensity) {
        return 0.0;
    }

    return std::clamp(bestPair / 0.18, 0.0, 1.0);
}

double darkCarrierScore(const cv::Mat& gray, const cv::Rect& localFaceBox) {
    const int sideWidth = std::max(8, localFaceBox.width);
    const int sideHeight = std::max(8, localFaceBox.height * 2);
    const int topBottomHeight = std::max(8, localFaceBox.height / 2);
    const cv::Rect leftBand{
        localFaceBox.x - sideWidth * 2,
        localFaceBox.y - localFaceBox.height / 2,
        sideWidth * 2,
        sideHeight};
    const cv::Rect rightBand{
        localFaceBox.x + localFaceBox.width,
        localFaceBox.y - localFaceBox.height / 2,
        sideWidth * 2,
        sideHeight};
    const cv::Rect topBand{
        localFaceBox.x - localFaceBox.width,
        localFaceBox.y - topBottomHeight,
        localFaceBox.width * 3,
        topBottomHeight};
    const cv::Rect bottomBand{
        localFaceBox.x - localFaceBox.width,
        localFaceBox.y + localFaceBox.height,
        localFaceBox.width * 3,
        topBottomHeight};

    const double left = darkRatio(gray, leftBand);
    const double right = darkRatio(gray, rightBand);
    const double top = darkRatio(gray, topBand);
    const double bottom = darkRatio(gray, bottomBand);
    const double sideFrame = std::min(left, right);
    const double verticalFrame = std::min(top, bottom);
    const double bestFrame = std::max(sideFrame, verticalFrame);
    if (bestFrame < kMinimumDarkBandRatio) {
        return 0.0;
    }

    return std::clamp((bestFrame - kMinimumDarkBandRatio) / 0.45, 0.0, 1.0);
}

double brightPanelScore(const cv::Mat& gray, const cv::Rect& localFaceBox) {
    const auto panelRect = scaleRectAroundCenter(localFaceBox, 2.15, gray.size());
    if (panelRect.area() <= localFaceBox.area()) {
        return 0.0;
    }

    cv::Mat panelMask = cv::Mat::zeros(gray.size(), CV_8U);
    cv::rectangle(panelMask, panelRect, cv::Scalar{255}, cv::FILLED);
    cv::rectangle(panelMask, clampRect(localFaceBox, gray.size()), cv::Scalar{0}, cv::FILLED);

    cv::Mat brightMask;
    cv::threshold(gray, brightMask, kBrightPixelThreshold, 255.0, cv::THRESH_BINARY);
    cv::bitwise_and(brightMask, panelMask, brightMask);

    const double panelArea = static_cast<double>(cv::countNonZero(panelMask));
    if (panelArea <= 0.0) {
        return 0.0;
    }

    const double ratio = static_cast<double>(cv::countNonZero(brightMask)) / panelArea;
    if (ratio < kMinimumBrightPanelRatio) {
        return 0.0;
    }

    const double surroundingDark = darkCarrierScore(gray, localFaceBox);
    return std::clamp((ratio - kMinimumBrightPanelRatio) / 0.35 + surroundingDark * 0.25, 0.0, 1.0);
}

} // namespace

DisplaySpoofDetector::DisplaySpoofDetector(double searchScale)
    : m_searchScale(std::max(2.5, searchScale)) {}

DisplaySpoofResult DisplaySpoofDetector::analyze(const cv::Mat& frame, const cv::Rect& faceBox) const {
    if (frame.empty() || faceBox.width <= 0 || faceBox.height <= 0) {
        return {};
    }

    const auto searchRect = scaleRectAroundCenter(faceBox, m_searchScale, frame.size());
    if (searchRect.area() <= faceBox.area()) {
        return {};
    }

    cv::Mat gray;
    const cv::Mat searchFrame = frame(searchRect);
    if (searchFrame.channels() == 4) {
        cv::cvtColor(searchFrame, gray, cv::COLOR_BGRA2GRAY);
    } else if (searchFrame.channels() == 3) {
        cv::cvtColor(searchFrame, gray, cv::COLOR_BGR2GRAY);
    } else {
        gray = searchFrame.clone();
    }

    cv::GaussianBlur(gray, gray, cv::Size{5, 5}, 0.0);

    cv::Mat edges;
    cv::Canny(gray, edges, 35.0, 115.0);
    cv::morphologyEx(
        edges,
        edges,
        cv::MORPH_CLOSE,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size{7, 7}));
    cv::dilate(edges, edges, cv::getStructuringElement(cv::MORPH_RECT, cv::Size{3, 3}));

    cv::Mat darkMask;
    cv::threshold(gray, darkMask, kDarkPixelThreshold, 255.0, cv::THRESH_BINARY_INV);
    cv::morphologyEx(
        darkMask,
        darkMask,
        cv::MORPH_CLOSE,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size{21, 21}));

    cv::Mat brightMask;
    cv::threshold(gray, brightMask, kBrightPixelThreshold, 255.0, cv::THRESH_BINARY);
    cv::morphologyEx(
        brightMask,
        brightMask,
        cv::MORPH_CLOSE,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size{13, 13}));

    const cv::Rect localFaceBox = translateRect(faceBox, searchRect.tl());
    const double edgeRectangle = contourRectangleScore(edges, localFaceBox);
    const double darkRectangle = contourRectangleScore(darkMask, localFaceBox);
    const double brightRectangle = contourRectangleScore(brightMask, localFaceBox) * 0.85;
    const double edgePair = edgePairScore(edges, localFaceBox) * 0.82;
    const double darkCarrier = darkCarrierScore(gray, localFaceBox) * 0.90;
    const double brightPanel = brightPanelScore(gray, localFaceBox) * 0.72;

    const std::vector<std::pair<double, std::string>> scores{
        {edgeRectangle, "large rectangular carrier"},
        {darkRectangle, "dark display body"},
        {brightRectangle, "bright photo/display panel"},
        {edgePair, "opposite display edges"},
        {darkCarrier, "dark bands around face"},
        {brightPanel, "bright flat panel around face"}};

    const auto best = std::max_element(
        scores.begin(),
        scores.end(),
        [](const auto& left, const auto& right) { return left.first < right.first; });
    if (best == scores.end()) {
        return {};
    }

    return {std::clamp(best->first, 0.0, 1.0), best->second};
}

} // namespace diploma::recognition
