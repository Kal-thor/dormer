set(CORE_DIR ${CMAKE_SOURCE_DIR}/src/core)
add_executable(tst_storage tst_storage.cpp
    ${CORE_DIR}/ulid.cpp ${CORE_DIR}/storage.cpp ${CORE_DIR}/library.cpp ${CORE_DIR}/pagedocument.cpp ${CORE_DIR}/searchindex.cpp ${CORE_DIR}/pagehistory.cpp ${CORE_DIR}/nodelistmodel.cpp ${CORE_DIR}/tags.cpp ${CORE_DIR}/links.cpp ${CORE_DIR}/styledtext.cpp ${CORE_DIR}/printout.cpp)
target_include_directories(tst_storage PRIVATE ${CORE_DIR})
target_link_libraries(tst_storage PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Sql Qt6::Test)
add_test(NAME tst_storage COMMAND tst_storage)
set_tests_properties(tst_storage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(tst_markdown tst_markdown.cpp ${CORE_DIR}/styledtext.cpp ${CORE_DIR}/printout.cpp)
target_include_directories(tst_markdown PRIVATE ${CORE_DIR})
target_link_libraries(tst_markdown PRIVATE Qt6::Gui Qt6::Test)
add_test(NAME tst_markdown COMMAND tst_markdown)
set_tests_properties(tst_markdown PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# printouts: Qt PDF when available
find_package(Qt6 QUIET COMPONENTS Pdf)
if(TARGET Qt6::Pdf)
    foreach(t tst_storage tst_markdown)
        target_link_libraries(${t} PRIVATE Qt6::Pdf)
        target_compile_definitions(${t} PRIVATE HAVE_QTPDF)
    endforeach()
endif()
