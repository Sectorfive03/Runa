/*
 * SPDX-FileCopyrightText: 2026 Sectorfive
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.kde.ki18n
import org.kde.kirigami as Kirigami

import win.sectorfive.runaplayer
import win.sectorfive.runaplayer.settings

SettingsBasePage {
    id: root

    // Snapshot of what Discord is currently showing / will show. Comes from
    // DiscordPresence so this page always reflects the real activity.
    property var preview: DiscordPresence.activityPreview
    readonly property bool hasActivity: root.preview.hasActivity === true
    readonly property string previewImage: {
        const image = root.preview.largeImage || ""
        return image.startsWith("http") ? image : ""
    }

    ColumnLayout {
        id: content

        spacing: Kirigami.Units.smallSpacing

        Kirigami.ListSectionHeader {
            text: KI18n.i18nc("@title", "Discord Rich Presence")
            Layout.fillWidth: true
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            type: Kirigami.MessageType.Information
            visible: true
            text: KI18n.i18nc("@info:usagetip",
                "Shows what you are playing on your Discord profile while Discord is running. " +
                "To set it up, create an application in the <a href=\"https://discord.com/developers/applications\">Discord Developer Portal</a>, " +
                "copy its <b>Application ID</b> below and optionally upload art assets named " +
                "<b>runa</b> (large image), <b>play</b> and <b>pause</b> (small images).")
            onLinkActivated: function(link) {
                Qt.openUrlExternally(link)
            }
        }

        GridLayout {
            columns: 2
            columnSpacing: Kirigami.Units.largeSpacing
            rowSpacing: Kirigami.Units.smallSpacing
            Layout.fillWidth: true
            Layout.topMargin: Kirigami.Units.smallSpacing

            CheckBox {
                id: enabledCheckBox

                Layout.columnSpan: 2
                text: KI18n.i18nc("@option:check", "Enable Discord Rich Presence")
                checked: DiscordSettings.enabled
                onClicked: {
                    DiscordSettings.enabled = checked
                    DiscordSettings.save()
                }
            }

            Label {
                text: KI18n.i18nc("@label:textbox", "Application ID")
                Layout.alignment: Qt.AlignRight
                enabled: DiscordSettings.enabled
            }

            RowLayout {
                spacing: Kirigami.Units.smallSpacing

                TextField {
                    id: clientIdField

                    Layout.preferredWidth: Kirigami.Units.gridUnit * 18
                    enabled: DiscordSettings.enabled
                    placeholderText: "123456789012345678"
                    inputMethodHints: Qt.ImhDigitsOnly
                    validator: RegularExpressionValidator { regularExpression: /[0-9]{0,25}/ }
                    text: DiscordSettings.clientId
                    onEditingFinished: {
                        const id = text.trim()
                        if (DiscordSettings.clientId !== id) {
                            DiscordSettings.clientId = id
                            DiscordSettings.save()
                        }
                    }
                }

                ToolTipButton {
                    toolTipText: KI18n.i18nc("@info:tooltip",
                        "The Application ID of your Discord application.<br>" +
                        "You can find it on the General Information page of your application " +
                        "on the Discord Developer Portal.")
                    Layout.preferredHeight: Kirigami.Units.iconSizes.medium
                }
            }

            Label {
                text: KI18n.i18nc("@label", "Status")
                Layout.alignment: Qt.AlignRight
            }

            RowLayout {
                spacing: Kirigami.Units.smallSpacing

                Rectangle {
                    Layout.preferredWidth: Kirigami.Units.smallSpacing * 2
                    Layout.preferredHeight: Layout.preferredWidth
                    radius: width / 2
                    color: DiscordPresence.connected
                           ? Kirigami.Theme.positiveTextColor
                           : DiscordPresence.status.startsWith("Error")
                             ? Kirigami.Theme.negativeTextColor
                             : Kirigami.Theme.disabledTextColor
                }

                Label {
                    text: DiscordPresence.status
                    font.bold: true
                    color: DiscordPresence.connected ? Kirigami.Theme.positiveTextColor : Kirigami.Theme.textColor
                }

                Button {
                    text: KI18n.i18nc("@action:button", "Open Developer Portal")
                    visible: DiscordSettings.enabled && !DiscordPresence.connected
                    onClicked: Qt.openUrlExternally("https://discord.com/developers/applications")
                }
            }
        }

        Kirigami.ListSectionHeader {
            text: KI18n.i18nc("@title", "Activity")
            Layout.fillWidth: true
            Layout.topMargin: Kirigami.Units.largeSpacing
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.smallSpacing

            enabled: DiscordSettings.enabled

            CheckBox {
                id: showArtworkCheckBox

                text: KI18n.i18nc("@option:check", "Show artwork")
                checked: DiscordSettings.showArtwork
                onClicked: {
                    DiscordSettings.showArtwork = checked
                    DiscordSettings.save()
                }

                ToolTip {
                    text: KI18n.i18nc("@info:tooltip",
                        "Uses the YouTube thumbnail, the IMDb poster found online or the " +
                        "album cover found online as the large image, and the application's " +
                        "<b>runa</b> art asset when nothing else is available.")
                    delay: RunaplayerApp.isAltKeyPressed ? 0 : Kirigami.Units.toolTipDelay
                    visible: showArtworkCheckBox.hovered && (GeneralSettings.showExplanatoryToolTips || RunaplayerApp.isAltKeyPressed)
                }
            }

            CheckBox {
                text: KI18n.i18nc("@option:check", "Show watched progress")
                checked: DiscordSettings.showProgress
                onClicked: {
                    DiscordSettings.showProgress = checked
                    DiscordSettings.save()
                }
            }

            CheckBox {
                text: KI18n.i18nc("@option:check", "Keep showing when paused")
                checked: DiscordSettings.showWhenPaused
                onClicked: {
                    DiscordSettings.showWhenPaused = checked
                    DiscordSettings.save()
                }
            }

            CheckBox {
                text: KI18n.i18nc("@option:check", "Show Runa Player link button")
                checked: DiscordSettings.showLinkButton
                onClicked: {
                    DiscordSettings.showLinkButton = checked
                    DiscordSettings.save()
                }
            }

            CheckBox {
                id: showMetadataButtonCheckBox

                text: KI18n.i18nc("@option:check", "Show IMDb / Deezer link button")
                enabled: DiscordSettings.enabled && DiscordSettings.onlineMetadata
                checked: DiscordSettings.showMetadataButton
                onClicked: {
                    DiscordSettings.showMetadataButton = checked
                    DiscordSettings.save()
                }

                ToolTip {
                    text: KI18n.i18nc("@info:tooltip",
                        "Adds a button linking to the IMDb page of the movie or series, " +
                        "or to the Deezer page of the song, when info was found online.")
                    delay: RunaplayerApp.isAltKeyPressed ? 0 : Kirigami.Units.toolTipDelay
                    visible: showMetadataButtonCheckBox.hovered && (GeneralSettings.showExplanatoryToolTips || RunaplayerApp.isAltKeyPressed)
                }
            }

            CheckBox {
                id: onlineMetadataCheckBox

                text: KI18n.i18nc("@option:check", "Look up missing movie & music info online")
                checked: DiscordSettings.onlineMetadata
                onClicked: {
                    DiscordSettings.onlineMetadata = checked
                    DiscordSettings.save()
                }

                ToolTip {
                    text: KI18n.i18nc("@info:tooltip",
                        "If a file has no tags or artwork, Runa searches IMDb for movies and series " +
                        "(title, year, IMDb rating, genres, poster) and Deezer for songs " +
                        "(artist, album, cover art) to show on Discord.<br>" +
                        "Only the file name or its tags are sent, never the file itself.")
                    delay: RunaplayerApp.isAltKeyPressed ? 0 : Kirigami.Units.toolTipDelay
                    visible: onlineMetadataCheckBox.hovered && (GeneralSettings.showExplanatoryToolTips || RunaplayerApp.isAltKeyPressed)
                }
            }
        }

        Kirigami.ListSectionHeader {
            text: KI18n.i18nc("@title", "Preview")
            Layout.fillWidth: true
            Layout.topMargin: Kirigami.Units.largeSpacing
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 120
            Layout.leftMargin: Kirigami.Units.largeSpacing
            radius: Kirigami.Units.smallSpacing
            color: Kirigami.Theme.alternateBackgroundColor

            RowLayout {
                anchors.fill: parent
                anchors.margins: Kirigami.Units.largeSpacing
                spacing: Kirigami.Units.largeSpacing

                Rectangle {
                    Layout.preferredWidth: 72
                    Layout.preferredHeight: 96
                    Layout.alignment: Qt.AlignVCenter
                    radius: Kirigami.Units.smallSpacing
                    clip: true
                    color: Kirigami.Theme.backgroundColor

                    Image {
                        id: previewArt

                        anchors.fill: parent
                        asynchronous: true
                        fillMode: Image.PreserveAspectCrop
                        source: root.previewImage
                        visible: status === Image.Ready
                    }

                    Image {
                        anchors.centerIn: parent
                        width: 44
                        height: 44
                        source: "qrc:/icons/64-apps-runa.png"
                        visible: previewArt.status !== Image.Ready
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: Kirigami.Units.smallSpacing

                    Label {
                        visible: !root.hasActivity
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        wrapMode: Text.WordWrap
                        color: Kirigami.Theme.disabledTextColor
                        text: !DiscordSettings.enabled
                              ? KI18n.i18nc("@info", "Enable Discord Rich Presence to see what will be shown on your profile.")
                              : !DiscordPresence.connected
                                ? KI18n.i18nc("@info", "Discord is not connected yet. The preview updates once something is playing.")
                                : KI18n.i18nc("@info", "Nothing is playing right now. Start a video or song to see what Discord will show.")
                    }

                    RowLayout {
                        visible: root.hasActivity
                        spacing: Kirigami.Units.smallSpacing

                        Rectangle {
                            Layout.preferredWidth: Kirigami.Units.smallSpacing * 1.5
                            Layout.preferredHeight: Layout.preferredWidth
                            radius: width / 2
                            color: root.preview.playing === true
                                   ? Kirigami.Theme.positiveTextColor
                                   : Kirigami.Theme.neutralTextColor
                        }

                        Label {
                            text: (root.preview.smallText || "").toUpperCase()
                            font.pointSize: Kirigami.Theme.smallFont.pointSize
                            font.weight: Font.DemiBold
                            color: Kirigami.Theme.disabledTextColor
                        }

                        Label {
                            visible: (root.preview.source || "").length > 0
                            text: root.preview.source || ""
                            font.pointSize: Kirigami.Theme.smallFont.pointSize
                            font.weight: Font.DemiBold
                            color: Kirigami.Theme.highlightColor
                        }
                    }

                    Label {
                        visible: root.hasActivity
                        Layout.fillWidth: true
                        text: root.preview.details || ""
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        maximumLineCount: 1
                    }

                    Label {
                        visible: root.hasActivity && (root.preview.state || "").length > 0
                        Layout.fillWidth: true
                        text: root.preview.state || ""
                        elide: Text.ElideRight
                        maximumLineCount: 1
                    }

                    Item { Layout.fillHeight: true }

                    RowLayout {
                        visible: root.hasActivity
                        spacing: Kirigami.Units.smallSpacing

                        Label {
                            visible: root.preview.hasProgress === true
                            Layout.fillWidth: true
                            text: KI18n.i18nc("@info", "Watched progress is shown")
                            font.pointSize: Kirigami.Theme.smallFont.pointSize
                            color: Kirigami.Theme.disabledTextColor
                            elide: Text.ElideRight
                        }

                        Label {
                            visible: (root.preview.linkUrl || "").length > 0
                            text: "<a href=\"" + (root.preview.linkUrl || "") + "\">" + (root.preview.linkLabel || "") + "</a>"
                            font.pointSize: Kirigami.Theme.smallFont.pointSize
                            onLinkActivated: function(link) {
                                Qt.openUrlExternally(link)
                            }
                        }
                    }
                }
            }
        }
    }
}
