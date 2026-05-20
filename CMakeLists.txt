cmake_minimum_required(VERSION 3.26)

project(
    DiplomaSurveillance
    VERSION 0.1.0
    DESCRIPTION "Modern diploma-friendly surveillance system"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs videoio objdetect dnn)
find_package(PostgreSQL REQUIRED)
find_package(nlohmann_json REQUIRED)

set(PROJECT_SOURCES
    src/app/Application.cpp
    src/app/Application.h
    src/app/Paths.cpp
    src/app/Paths.h
    src/app/main.cpp
    src/core/AppConfig.h
    src/core/FaceProfile.h
    src/core/RecognitionEvent.h
    src/infrastructure/ConfigLoader.cpp
    src/infrastructure/ConfigLoader.h
    src/infrastructure/ProfileCatalogLoader.cpp
    src/infrastructure/ProfileCatalogLoader.h
    src/infrastructure/WatchlistLoader.cpp
    src/infrastructure/WatchlistLoader.h
    src/recognition/AntiSpoofingAnalyzer.cpp
    src/recognition/AntiSpoofingAnalyzer.h
    src/recognition/DisplaySpoofDetector.cpp
    src/recognition/DisplaySpoofDetector.h
    src/recognition/FaceDetector.cpp
    src/recognition/FaceDetector.h
    src/recognition/PhoneDetector.cpp
    src/recognition/PhoneDetector.h
    src/recognition/SimpleFaceRecognizer.cpp
    src/recognition/SimpleFaceRecognizer.h
    src/services/SnapshotService.cpp
    src/services/SnapshotService.h
    src/services/FaceEnrollmentService.cpp
    src/services/FaceEnrollmentService.h
    src/services/SurveillanceService.cpp
    src/services/SurveillanceService.h
    src/storage/PgRepository.cpp
    src/storage/PgRepository.h
    src/ui/CameraFeedWidget.cpp
    src/ui/CameraFeedWidget.h
    src/ui/AddSourceDialog.cpp
    src/ui/AddSourceDialog.h
    src/ui/CameraCatalogDialog.cpp
    src/ui/CameraCatalogDialog.h
    src/ui/DashboardPage.cpp
    src/ui/DashboardPage.h
    src/ui/EventLogDialog.cpp
    src/ui/EventLogDialog.h
    src/ui/LoadingDialog.cpp
    src/ui/LoadingDialog.h
    src/ui/MainWindow.cpp
    src/ui/MainWindow.h
    src/ui/PeopleDirectoryDialog.cpp
    src/ui/PeopleDirectoryDialog.h
    src/ui/RegisterPersonDialog.cpp
    src/ui/RegisterPersonDialog.h
    src/video/VideoSourceWorker.cpp
    src/video/VideoSourceWorker.h
)

set(DEMO_ASSET_GENERATOR_SOURCES
    src/tools/DemoDataGenerator.cpp
)

add_executable(DiplomaSurveillance ${PROJECT_SOURCES})
add_executable(DiplomaDemoDataGenerator ${DEMO_ASSET_GENERATOR_SOURCES})

target_include_directories(DiplomaSurveillance PRIVATE src)
target_include_directories(DiplomaDemoDataGenerator PRIVATE src)

target_link_libraries(
    DiplomaSurveillance
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        PostgreSQL::PostgreSQL
        nlohmann_json::nlohmann_json
        ${OpenCV_LIBS}
)

target_link_libraries(
    DiplomaDemoDataGenerator
    PRIVATE
        ${OpenCV_LIBS}
)

target_compile_definitions(
    DiplomaSurveillance
    PRIVATE
        DIPLOMA_PROJECT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        DIPLOMA_ENABLE_DNN_RECOGNITION
)

target_compile_definitions(
    DiplomaDemoDataGenerator
    PRIVATE
        DIPLOMA_PROJECT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)

if(MSVC)
    target_compile_options(
        DiplomaSurveillance
        PRIVATE
            /W4
            /permissive-
            /utf-8
            /EHsc
            /FS
    )
    target_compile_options(
        DiplomaDemoDataGenerator
        PRIVATE
            /W4
            /permissive-
            /utf-8
            /EHsc
            /FS
    )
else()
    target_compile_options(
        DiplomaSurveillance
        PRIVATE
            -Wall
            -Wextra
            -Wpedantic
    )
    target_compile_options(
        DiplomaDemoDataGenerator
        PRIVATE
            -Wall
            -Wextra
            -Wpedantic
    )
endif()

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${PROJECT_SOURCES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${DEMO_ASSET_GENERATOR_SOURCES})
