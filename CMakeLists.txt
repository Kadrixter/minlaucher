
cmake_minimum_required(VERSION 3.21)
project(MiniLauncher VERSION 1.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
    set(CMAKE_INSTALL_PREFIX "C:/Program Files/minlaucher" CACHE PATH
        "Installation directory" FORCE)
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets Network Svg)
qt_standard_project_setup()
# Zasoby (czcionka, ikona, splashe) z launcher.qrc muszą być wkompilowane.
set(CMAKE_AUTORCC ON)

qt_add_executable(MiniLauncher
    main.cpp
    launcher.h
    launcher.cpp
    microsoftauth.h
    microsoftauth.cpp
    vanillainstaller.h
    vanillainstaller.cpp
    quicklaunch.cpp
    javaruntime.cpp
    performance.h
    performance.cpp
    usermods.h
    usermods.cpp
    addmods.cpp
    updater.h
    updater.cpp
    particles.h
    particles.cpp
    background.h
    background.cpp
    settingsdialog.h
    settingsdialog.cpp
    launcher.qrc
)

# Wersja aplikacji (porównywana z tagiem wydania na GitHubie przez updater).
target_compile_definitions(MiniLauncher PRIVATE
    MINLAUCHER_VERSION="${PROJECT_VERSION}")

# Ikona pliku .exe (smocze jajko).
if(WIN32)
    target_sources(MiniLauncher PRIVATE minlaucher.rc)
endif()

# Aplikacja okienkowa, bez dodatkowego okna konsoli.
set_target_properties(MiniLauncher PROPERTIES WIN32_EXECUTABLE TRUE)

target_link_libraries(MiniLauncher PRIVATE
    Qt6::Widgets
    Qt6::Network
    Qt6::Svg
)

if(WIN32)
    target_link_libraries(MiniLauncher PRIVATE Crypt32)
endif()

if(WIN32)
    install(TARGETS MiniLauncher RUNTIME DESTINATION .)
else()
    include(GNUInstallDirs)
    install(TARGETS MiniLauncher RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES packaging/minilauncher.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES assets/minilauncher.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()

if(WIN32)
    find_program(MINILAUNCHER_WINDEPLOYQT_EXECUTABLE
        NAMES windeployqt
        HINTS "${Qt6_DIR}/../../../bin"
        REQUIRED
    )

    add_custom_command(TARGET MiniLauncher POST_BUILD
        COMMAND "${MINILAUNCHER_WINDEPLOYQT_EXECUTABLE}"
            --no-translations
            --dir "$<TARGET_FILE_DIR:MiniLauncher>"
            "$<TARGET_FILE:MiniLauncher>"
        COMMENT "Deploying Qt runtime libraries beside MiniLauncher"
        VERBATIM
    )

    qt_generate_deploy_app_script(
        TARGET MiniLauncher
        OUTPUT_SCRIPT deploy_script
        NO_UNSUPPORTED_PLATFORM_ERROR
    )
    install(SCRIPT ${deploy_script})
    install(FILES
        "$<TARGET_FILE:Qt6::Core>"
        "$<TARGET_FILE:Qt6::Gui>"
        "$<TARGET_FILE:Qt6::Network>"
        "$<TARGET_FILE:Qt6::Svg>"
        "$<TARGET_FILE:Qt6::Widgets>"
        DESTINATION .
    )
endif()