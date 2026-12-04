# CMake generated Testfile for 
# Source directory: D:/project_source/ObjectKart
# Build directory: D:/project_source/ObjectKart/Build
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test("engine-tests" "D:/project_source/ObjectKart/Build/ObjectKartTests.exe" "D:/project_source/ObjectKart/Content")
set_tests_properties("engine-tests" PROPERTIES  WORKING_DIRECTORY "D:/project_source/ObjectKart/Build" _BACKTRACE_TRIPLES "D:/project_source/ObjectKart/CMakeLists.txt;84;add_test;D:/project_source/ObjectKart/CMakeLists.txt;0;")
add_test("content-validation" "D:/project_source/ObjectKart/Build/ObjectKart.exe" "--validate-content" "--content" "D:/project_source/ObjectKart/Content")
set_tests_properties("content-validation" PROPERTIES  WORKING_DIRECTORY "D:/project_source/ObjectKart/Build" _BACKTRACE_TRIPLES "D:/project_source/ObjectKart/CMakeLists.txt;85;add_test;D:/project_source/ObjectKart/CMakeLists.txt;0;")
add_test("headless-race" "D:/project_source/ObjectKart/Build/ObjectKart.exe" "--headless-race" "--content" "D:/project_source/ObjectKart/Content")
set_tests_properties("headless-race" PROPERTIES  WORKING_DIRECTORY "D:/project_source/ObjectKart/Build" _BACKTRACE_TRIPLES "D:/project_source/ObjectKart/CMakeLists.txt;86;add_test;D:/project_source/ObjectKart/CMakeLists.txt;0;")
