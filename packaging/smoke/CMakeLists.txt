cmake_minimum_required(VERSION 3.25)
project(FaristolPackageSmoke LANGUAGES CXX)

find_package(Qt6 6.10 REQUIRED COMPONENTS Qml QuickControls2 Widgets)
add_executable(qml-import-check qml-import-check.cpp)
target_compile_features(qml-import-check PRIVATE cxx_std_20)
target_link_libraries(qml-import-check PRIVATE Qt6::Qml Qt6::QuickControls2 Qt6::Widgets)
