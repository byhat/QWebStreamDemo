qt_add_executable(webstream-example
    main.cpp
    AppCore.h
    AppCore.cpp
    certs.qrc
)

qt_add_qml_module(webstream-example
    URI WebStreamExample
    VERSION 1.0
    QML_FILES Main.qml
)

target_link_libraries(webstream-example PRIVATE
    Qt6::Quick
    Qt6::QuickControls2
    WebStream::QWebStream
)

set_target_properties(webstream-example PROPERTIES
    WIN32_EXECUTABLE TRUE
)
