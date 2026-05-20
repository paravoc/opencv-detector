#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/objdetect.hpp>
#include <opencv2/videoio.hpp>

#include <cmath>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr int kFrameWidth = 1280;
constexpr int kFrameHeight = 720;
constexpr int kFramesPerSegment = 120;
constexpr int kFrameRate = 24;

std::filesystem::path projectRoot() {
    return std::filesystem::path{DIPLOMA_PROJECT_SOURCE_DIR};
}

cv::Mat loadImage(const std::filesystem::path& path) {
    cv::Mat image = cv::imread(path.string(), cv::IMREAD_COLOR);
    if (image.empty()) {
        throw std::runtime_error("Failed to load image: " + path.string());
    }
    return image;
}

cv::Mat createSyntheticPortrait(const cv::Scalar& background, const cv::Scalar& shirt, const cv::Scalar& skin) {
    cv::Mat image{720, 720, CV_8UC3, background};
    cv::rectangle(image, cv::Rect{0, 430, 720, 290}, cv::Scalar{28, 32, 42}, cv::FILLED);
    cv::ellipse(image, cv::Point{360, 650}, cv::Size{220, 180}, 0.0, 180.0, 360.0, shirt, cv::FILLED);
    cv::ellipse(image, cv::Point{360, 300}, cv::Size{150, 190}, 0.0, 0.0, 360.0, skin, cv::FILLED);
    cv::ellipse(image, cv::Point{360, 178}, cv::Size{155, 72}, 0.0, 180.0, 360.0, cv::Scalar{34, 30, 28}, cv::FILLED);
    cv::circle(image, cv::Point{305, 295}, 16, cv::Scalar{34, 42, 55}, cv::FILLED);
    cv::circle(image, cv::Point{415, 295}, 16, cv::Scalar{34, 42, 55}, cv::FILLED);
    cv::ellipse(image, cv::Point{360, 360}, cv::Size{44, 18}, 0.0, 0.0, 180.0, cv::Scalar{72, 58, 62}, 4);
    cv::line(image, cv::Point{330, 410}, cv::Point{390, 410}, cv::Scalar{74, 54, 62}, 5, cv::LINE_AA);
    cv::GaussianBlur(image, image, cv::Size{3, 3}, 0.0);
    return image;
}

cv::Mat loadImageOrSynthetic(
    const std::filesystem::path& path,
    const cv::Scalar& background,
    const cv::Scalar& shirt,
    const cv::Scalar& skin) {
    cv::Mat image = cv::imread(path.string(), cv::IMREAD_COLOR);
    if (!image.empty()) {
        return image;
    }

    return createSyntheticPortrait(background, shirt, skin);
}

cv::Rect clampRect(const cv::Rect& rect, const cv::Size& bounds) {
    const int x = std::max(0, rect.x);
    const int y = std::max(0, rect.y);
    const int width = std::min(rect.width, bounds.width - x);
    const int height = std::min(rect.height, bounds.height - y);
    return cv::Rect{x, y, std::max(1, width), std::max(1, height)};
}

cv::Rect centerSquare(const cv::Size& size) {
    const int side = std::min(size.width, size.height);
    return cv::Rect{
        (size.width - side) / 2,
        (size.height - side) / 2,
        side,
        side};
}

cv::Rect largestFaceRect(const cv::Mat& image, cv::CascadeClassifier& classifier) {
    cv::Mat grayscale;
    cv::cvtColor(image, grayscale, cv::COLOR_BGR2GRAY);
    cv::equalizeHist(grayscale, grayscale);

    std::vector<cv::Rect> boxes;
    classifier.detectMultiScale(
        grayscale,
        boxes,
        1.1,
        5,
        cv::CASCADE_SCALE_IMAGE,
        cv::Size(72, 72));

    if (boxes.empty()) {
        return centerSquare(image.size());
    }

    auto largest = boxes.front();
    for (const auto& box : boxes) {
        if (box.area() > largest.area()) {
            largest = box;
        }
    }

    const int expandX = static_cast<int>(largest.width * 0.28);
    const int expandY = static_cast<int>(largest.height * 0.34);
    return clampRect(
        cv::Rect{
            largest.x - expandX,
            largest.y - expandY,
            largest.width + expandX * 2,
            largest.height + expandY * 2},
        image.size());
}

cv::Mat resizeSquare(const cv::Mat& image, int side) {
    cv::Mat resized;
    cv::resize(image, resized, cv::Size{side, side}, 0.0, 0.0, cv::INTER_LINEAR);
    return resized;
}

cv::Mat extractFace(const cv::Mat& image, cv::CascadeClassifier& classifier) {
    const auto faceRect = largestFaceRect(image, classifier);
    return resizeSquare(image(faceRect).clone(), 420);
}

cv::Mat adjustImage(const cv::Mat& image, double alpha, int beta, double rotationDegrees) {
    cv::Mat adjusted;
    image.convertTo(adjusted, -1, alpha, beta);

    const cv::Point2f center{
        static_cast<float>(adjusted.cols) / 2.0f,
        static_cast<float>(adjusted.rows) / 2.0f};

    const auto transform = cv::getRotationMatrix2D(center, rotationDegrees, 1.0);
    cv::Mat rotated;
    cv::warpAffine(
        adjusted,
        rotated,
        transform,
        adjusted.size(),
        cv::INTER_LINEAR,
        cv::BORDER_REFLECT);
    return rotated;
}

void ensureDirectories() {
    std::filesystem::create_directories(projectRoot() / "assets" / "demo");
    std::filesystem::create_directories(projectRoot() / "data" / "samples");
    std::filesystem::create_directories(projectRoot() / "data" / "watchlist" / "Lena_Demo");
}

void writeProfileJson() {
    const auto profilePath = projectRoot() / "data" / "watchlist" / "Lena_Demo" / "profile.json";
    std::ofstream stream{profilePath, std::ios::binary};
    if (!stream.is_open()) {
        throw std::runtime_error("Failed to write profile metadata: " + profilePath.string());
    }

    stream
        << "{\n"
        << "  \"full_name\": \"Lena Demo\",\n"
        << "  \"department\": \"Operations\",\n"
        << "  \"role\": \"Demo Subject\",\n"
        << "  \"access_level\": \"Level 3\",\n"
        << "  \"card_id\": \"DEMO-001\"\n"
        << "}\n";
}

void writeWatchlistImages(const cv::Mat& faceImage) {
    const auto directory = projectRoot() / "data" / "watchlist" / "Lena_Demo";
    const auto imageOne = directory / "01.jpg";
    const auto imageTwo = directory / "02.jpg";

    if (!cv::imwrite(imageOne.string(), faceImage)) {
        throw std::runtime_error("Failed to write watchlist image: " + imageOne.string());
    }

    const auto variant = adjustImage(faceImage, 1.06, 8, -4.0);
    if (!cv::imwrite(imageTwo.string(), variant)) {
        throw std::runtime_error("Failed to write watchlist image: " + imageTwo.string());
    }
}

cv::Mat createBackground(int frameIndex, bool knownSegment) {
    cv::Mat canvas{kFrameHeight, kFrameWidth, CV_8UC3, cv::Scalar{8, 14, 22}};

    for (int row = 0; row < canvas.rows; ++row) {
        const double ratio = static_cast<double>(row) / static_cast<double>(canvas.rows - 1);
        const auto color = knownSegment
            ? cv::Scalar{
                  24.0 + ratio * 18.0,
                  18.0 + ratio * 22.0,
                  9.0 + ratio * 12.0}
            : cv::Scalar{
                  28.0 + ratio * 16.0,
                  12.0 + ratio * 12.0,
                  10.0 + ratio * 10.0};
        cv::line(canvas, cv::Point{0, row}, cv::Point{canvas.cols, row}, color, 1, cv::LINE_8);
    }

    const int pulse = static_cast<int>(6.0 * std::sin(frameIndex * 0.08));
    cv::rectangle(
        canvas,
        cv::Rect{90, 80, 1100, 560},
        knownSegment
            ? cv::Scalar{
                  static_cast<double>(62 + pulse),
                  static_cast<double>(152 + pulse),
                  static_cast<double>(82 + pulse)}
            : cv::Scalar{
                  static_cast<double>(58 + pulse),
                  static_cast<double>(82 + pulse),
                  static_cast<double>(196 + pulse)},
        2,
        cv::LINE_AA);

    for (int x = 130; x < 1180; x += 110) {
        cv::line(canvas, cv::Point{x, 110}, cv::Point{x, 610}, cv::Scalar{18, 28, 40}, 1, cv::LINE_AA);
    }
    for (int y = 110; y < 610; y += 90) {
        cv::line(canvas, cv::Point{130, y}, cv::Point{1180, y}, cv::Scalar{18, 28, 40}, 1, cv::LINE_AA);
    }

    return canvas;
}

void pasteCentered(cv::Mat& canvas, const cv::Mat& faceImage, double scale, int offsetX, int offsetY) {
    cv::Mat scaled;
    cv::resize(faceImage, scaled, cv::Size{}, scale, scale, cv::INTER_LINEAR);

    const int x = (canvas.cols - scaled.cols) / 2 + offsetX;
    const int y = (canvas.rows - scaled.rows) / 2 + offsetY;
    const auto target = clampRect(cv::Rect{x, y, scaled.cols, scaled.rows}, canvas.size());

    const int srcX = target.x - x;
    const int srcY = target.y - y;
    const cv::Rect sourceRect{srcX, srcY, target.width, target.height};
    scaled(sourceRect).copyTo(canvas(target));
}

std::string timestampForFrame(int frameIndex) {
    std::tm baseTime{};
    baseTime.tm_year = 126;
    baseTime.tm_mon = 3;
    baseTime.tm_mday = 17;
    baseTime.tm_hour = 14;
    baseTime.tm_min = 23;
    baseTime.tm_sec = 0;

    const auto seconds = frameIndex / kFrameRate;
    const auto timeValue = std::mktime(&baseTime) + seconds;

    std::tm localTime{};
#ifdef _WIN32
    localtime_s(&localTime, &timeValue);
#else
    localtime_r(&timeValue, &localTime);
#endif

    std::ostringstream stream;
    stream << std::put_time(&localTime, "%Y-%m-%d %H:%M:%S");
    return stream.str();
}

cv::Mat composeScene(
    const cv::Mat& faceImage,
    int frameIndex,
    bool knownSegment,
    const std::string& cameraLabel,
    const std::string& subjectLabel) {
    auto frame = createBackground(frameIndex, knownSegment);

    const double segmentPhase =
        static_cast<double>(frameIndex % kFramesPerSegment) / static_cast<double>(kFramesPerSegment);
    const double scale = knownSegment ? 1.18 + segmentPhase * 0.08 : 1.10 + segmentPhase * 0.12;
    const int offsetX = knownSegment
        ? static_cast<int>(std::sin(frameIndex * 0.06) * 18.0)
        : static_cast<int>(std::cos(frameIndex * 0.05) * 24.0);
    const int offsetY = knownSegment
        ? static_cast<int>(std::cos(frameIndex * 0.04) * 10.0)
        : static_cast<int>(std::sin(frameIndex * 0.03) * 14.0);

    pasteCentered(frame, faceImage, scale, offsetX, offsetY);

    cv::putText(
        frame,
        cameraLabel,
        cv::Point{128, 124},
        cv::FONT_HERSHEY_SIMPLEX,
        0.8,
        cv::Scalar{230, 238, 246},
        2,
        cv::LINE_AA);

    cv::putText(
        frame,
        timestampForFrame(frameIndex),
        cv::Point{935, 124},
        cv::FONT_HERSHEY_SIMPLEX,
        0.7,
        cv::Scalar{194, 210, 223},
        2,
        cv::LINE_AA);

    cv::putText(
        frame,
        subjectLabel,
        cv::Point{128, 650},
        cv::FONT_HERSHEY_SIMPLEX,
        0.9,
        knownSegment ? cv::Scalar{110, 234, 190} : cv::Scalar{118, 142, 255},
        2,
        cv::LINE_AA);

    cv::putText(
        frame,
        knownSegment ? "Tracking profile from watchlist" : "Unknown visitor segment",
        cv::Point{128, 682},
        cv::FONT_HERSHEY_SIMPLEX,
        0.58,
        cv::Scalar{172, 188, 202},
        1,
        cv::LINE_AA);

    return frame;
}

void createDemoVideo(const cv::Mat& knownFace, const cv::Mat& guestFace) {
    const auto videoPath = projectRoot() / "data" / "samples" / "demo_faces.avi";
    cv::VideoWriter writer;

    const auto openWriter = [&](int codec) {
        return writer.open(videoPath.string(), codec, kFrameRate, cv::Size{kFrameWidth, kFrameHeight});
    };

    if (!openWriter(cv::VideoWriter::fourcc('M', 'J', 'P', 'G'))
        && !openWriter(cv::VideoWriter::fourcc('X', 'V', 'I', 'D'))) {
        throw std::runtime_error("Failed to open video writer for: " + videoPath.string());
    }

    const int totalFrames = kFramesPerSegment * 3;
    for (int frameIndex = 0; frameIndex < totalFrames; ++frameIndex) {
        const bool knownSegment = frameIndex < kFramesPerSegment || frameIndex >= (kFramesPerSegment * 2);
        const auto& sourceFace = knownSegment ? knownFace : guestFace;
        const auto cameraLabel = knownSegment ? "Camera 01 - Lobby Demo" : "Camera 02 - Visitor Gate";
        const auto subjectLabel = knownSegment ? "Lena Demo" : "Guest Subject";
        writer.write(composeScene(sourceFace, frameIndex, knownSegment, cameraLabel, subjectLabel));
    }
}

} // namespace

int main() {
    try {
        ensureDirectories();

        const auto cascadePath = projectRoot() / "assets" / "models" / "haarcascade_frontalface_default.xml";
        cv::CascadeClassifier classifier;
        if (!classifier.load(cascadePath.string())) {
            throw std::runtime_error("Failed to load cascade for demo generator: " + cascadePath.string());
        }

        const auto knownSource = loadImageOrSynthetic(
            projectRoot() / "assets" / "demo" / "source_lena.jpg",
            cv::Scalar{34, 50, 62},
            cv::Scalar{58, 118, 96},
            cv::Scalar{178, 136, 112});
        const auto guestSource = loadImageOrSynthetic(
            projectRoot() / "assets" / "demo" / "source_guest.jpg",
            cv::Scalar{54, 42, 58},
            cv::Scalar{82, 74, 142},
            cv::Scalar{154, 116, 98});

        const auto knownFace = extractFace(knownSource, classifier);
        const auto guestFace = extractFace(guestSource, classifier);

        writeProfileJson();
        writeWatchlistImages(knownFace);
        createDemoVideo(knownFace, guestFace);

        std::cout << "Demo watchlist and video generated in " << projectRoot().string() << '\n';
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << exception.what() << '\n';
        return 1;
    }
}
