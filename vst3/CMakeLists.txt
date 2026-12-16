project(DwskrtwEQ VERSION 0.5.0 LANGUAGES CXX)

include(FetchContent)
set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "")
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "")
set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "")
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "")

# sdk загружается в каталог сборки при первой настройке проекта
FetchContent_Declare(vst3sdk
        GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
        GIT_TAG v3.8.1_build_84
        GIT_SHALLOW TRUE
        GIT_SUBMODULES base cmake pluginterfaces public.sdk
        GIT_SUBMODULES_RECURSE FALSE
        EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(vst3sdk)
smtg_enable_vst3_sdk()

smtg_add_vst3plugin(DwskrtwEQ plugin.cpp)
target_compile_features(DwskrtwEQ PRIVATE cxx_std_17)
target_link_libraries(DwskrtwEQ PRIVATE sdk VST_PLUGIN_EQ_PL)
target_compile_definitions(DwskrtwEQ PRIVATE DWSKRTWEQ_VERSION="${PROJECT_VERSION}")

smtg_target_add_plugin_resources(DwskrtwEQ RESOURCES "${vst3sdk_SOURCE_DIR}/LICENSE.txt")

if(APPLE)
    target_sources(DwskrtwEQ PRIVATE editor.mm)
    set_source_files_properties(editor.mm test_editor.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(DwskrtwEQ PRIVATE "-framework Cocoa")
    smtg_target_set_bundle(DwskrtwEQ
            BUNDLE_IDENTIFIER "com.dmitriichaus.pleq"
            COMPANY_NAME "DmitriiChaus"
    )
    configure_file(Info.plist.in Info.plist @ONLY)
    set_target_properties(DwskrtwEQ PROPERTIES
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
    )

    # после создания moduleinfo.json подпись должна охватывать и этот ресурс
    add_custom_command(TARGET DwskrtwEQ POST_BUILD
            COMMAND /usr/bin/codesign --force --sign - "$<TARGET_BUNDLE_DIR:DwskrtwEQ>"
            VERBATIM
    )
endif()

# тест загружает собранный плагин так же, как это делает хост на macos
if(APPLE)
    set(module_loader "${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/hosting/module_mac.mm")
    set_source_files_properties("${module_loader}" PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    add_executable(vst3_tests test_plugin.cpp test_editor.mm "${vst3sdk_SOURCE_DIR}/public.sdk/source/common/memorystream.cpp" "${module_loader}")
    target_compile_features(vst3_tests PRIVATE cxx_std_17)
    target_link_libraries(vst3_tests PRIVATE sdk_hosting VST_PLUGIN_EQ_PL "-framework Cocoa")
    target_compile_definitions(vst3_tests PRIVATE
            DWSKRTWEQ_TEST_BUNDLE="$<TARGET_BUNDLE_DIR:DwskrtwEQ>"
    )
    add_dependencies(vst3_tests DwskrtwEQ)
    add_test(NAME vst3_tests COMMAND vst3_tests)
endif()
