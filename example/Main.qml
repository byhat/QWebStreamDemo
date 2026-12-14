import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Demo

ApplicationWindow {
    id: root
    width: 800
    height: 520
    title: "QWebStreamDemo — Qt6 <-> WebRTC"
    color: "#12161c"
    visible: true

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 10

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            radius: 8
            color: "#1b222b"

            RowLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 12

                Rectangle {
                    width: 14; height: 14; radius: 7
                    color: Streamer.peerConnected ? "#4cd964" :
                           Streamer.state.indexOf("error") === 0 ? "#e05260" : "#f5c518"
                }
                ColumnLayout {
                    spacing: 0
                    Label {
                        text: "Status: " + Streamer.state
                        color: "#e8edf3"
                        font.bold: true
                    }
                    Label {
                        text: Streamer.url + "  ·  " + Streamer.fps + " fps"
                        color: "#7f94a8"; font.pixelSize: 11
                    }
                }
                Item { Layout.fillWidth: true }
                CheckBox {
                    text: "streaming"
                    checked: Streamer.streamingEnabled
                    onToggled: checked ? AppCore.applyConfig(portBox.value, httpsBox.checked)
                                       : Streamer.streamingEnabled = false
                }
                SpinBox {
                    id: portBox
                    editable: true
                    from: 1024; to: 65535
                    onValueModified: if (Streamer.streamingEnabled)
                                        AppCore.applyConfig(value, httpsBox.checked)
                }
                CheckBox {
                    id: httpsBox
                    text: "https"
                    enabled: AppCore.tlsAvailable
                    onToggled: if (Streamer.streamingEnabled)
                                   AppCore.applyConfig(portBox.value, checked)
                }
                Label { text: "uptime " + AppCore.uptime; color: "#7f94a8" }
            }
        }

        Connections {
            target: Streamer
            function onUrlChanged() {
                const m = Streamer.url.match(/:(\d+)$/)
                if (m)
                    portBox.value = Number(m[1])
                httpsBox.checked = Streamer.url.startsWith("https://")
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 8
                color: "#1b222b"

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 8

                    Label {
                        text: "C++ class in QML (Q_PROPERTY / Q_INVOKABLE)"
                        color: "#7f94a8"; font.pixelSize: 11
                    }

                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: AppCore.counter
                        font.pixelSize: 52
                        font.bold: true
                        color: AppCore.accent
                    }

                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 8
                        Button { text: "+1"; onClicked: AppCore.bump(1) }
                        Button { text: "-5"; onClicked: AppCore.bump(-5) }
                        Button { text: "reset"; onClicked: AppCore.reset() }
                        Button { text: "color"; onClicked: AppCore.randomAccent() }
                    }

                    Slider {
                        id: slider
                        Layout.fillWidth: true
                        from: 0; to: 500; stepSize: 1
                        value: AppCore.counter
                        onMoved: AppCore.counter = value
                    }

                    Label {
                        text: "Q_PROPERTY QString — two-way binding:"
                        color: "#7f94a8"; font.pixelSize: 11
                    }
                    TextField {
                        Layout.fillWidth: true
                        selectByMouse: true
                        placeholderText: "type here — input arrives from the browser"
                        text: AppCore.message
                        onTextEdited: AppCore.message = text
                    }

                    Label {
                        text: "Log (Q_PROPERTY QStringList as a model):"
                        color: "#7f94a8"; font.pixelSize: 11
                    }
                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 2
                        model: AppCore.log
                        delegate: Label {
                            width: ListView.view.width
                            text: modelData
                            color: "#93a7ba"
                            font.pixelSize: 10
                            elide: Text.ElideMiddle
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 8
                color: "#1b222b"

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 8

                    Label {
                        text: "Drag the ball, wheel over the pad, scroll the list below"
                        color: "#7f94a8"; font.pixelSize: 11
                    }

                    Rectangle {
                        id: pad
                        Layout.fillWidth: true
                        Layout.preferredHeight: 140
                        radius: 6
                        color: "#232c36"
                        border.width: 1
                        border.color: AppCore.accent

                        Rectangle {
                            id: ball
                            width: 40; height: 40; radius: 20
                            color: AppCore.accent
                            opacity: 0.9
                            x: (parent.width - width) / 2
                            y: (parent.height - height) / 2
                        }

                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                            property point grabOffset: "0,0"
                            onPressed: function(mouse) {
                                grabOffset = Qt.point(mouse.x - ball.x, mouse.y - ball.y)
                                AppCore.pushLog("press: " + Math.round(mouse.x) + "," + Math.round(mouse.y))
                            }
                            onPositionChanged: function(mouse) {
                                if (!pressed)
                                    return
                                ball.x = Math.max(0, Math.min(pad.width - ball.width, mouse.x - grabOffset.x))
                                ball.y = Math.max(0, Math.min(pad.height - ball.height, mouse.y - grabOffset.y))
                            }
                            onWheel: function(wheel) {
                                const d = wheel.angleDelta.y > 0 ? 6 : -6
                                ball.width = Math.max(20, Math.min(96, ball.width + d))
                                ball.height = ball.width
                                AppCore.pushLog("wheel: ball size " + ball.width)
                            }
                        }
                    }

                    Label {
                        text: "ScrollView — scroll test (wheel / drag / scrollbar):"
                        color: "#7f94a8"; font.pixelSize: 11
                    }

                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true

                        ColumnLayout {
                            width: parent.width
                            spacing: 4

                            Repeater {
                                model: 40
                                delegate: Rectangle {
                                    required property int index
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 34
                                    radius: 5
                                    color: index % 2 ? "#202932" : "#1a222b"
                                    border.width: 1
                                    border.color: "#2b3742"

                                    Label {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 10
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "Row " + index
                                        color: "#93a7ba"
                                    }

                                    Label {
                                        anchors.right: parent.right
                                        anchors.rightMargin: 10
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "click me"
                                        color: "#5f7789"
                                        font.pixelSize: 10
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: AppCore.pushLog("row " + index + " clicked")
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: "Open in a browser (a phone on the same LAN works too): " + Streamer.url
            color: "#61778c"
            font.pixelSize: 11
        }
    }
}
