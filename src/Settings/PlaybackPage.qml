/*
 * SPDX-FileCopyrightText: 2020 George Florea Bănuș <georgefb899@gmail.com>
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

    GridLayout {
        id: content

        columns: 2

        // Seek Small Step
        Label {
            text: KI18n.i18nc("@label:spinbox", "Seek small step")
            Layout.alignment: Qt.AlignRight
        }

        RowLayout {

            SpinBox {
                id: seekSmallStep
                editable: true
                from: 0
                to: 100
                value: PlaybackSettings.seekSmallStep
                onValueModified: {
                    PlaybackSettings.seekSmallStep = seekSmallStep.value
                    PlaybackSettings.save()
                }
            }

            ToolTipButton {
                toolTipText: KI18n.i18nc("@info:tooltip seek small step setting",
                                   "How much to seek when triggering the corresponding action.")
            }
        }

        // Seek Medium Step
        Label {
            text: KI18n.i18nc("@label:spinbox", "Seek medium step")
            Layout.alignment: Qt.AlignRight
        }

        RowLayout {

            SpinBox {
                id: seekMediumStep
                editable: true
                from: 0
                to: 100
                value: PlaybackSettings.seekMediumStep
                onValueModified: {
                    PlaybackSettings.seekMediumStep = seekMediumStep.value
                    PlaybackSettings.save()
                }
            }

            ToolTipButton {
                toolTipText: KI18n.i18nc("@info:tooltip seek medium step setting",
                                   "How much to seek when triggering the corresponding action.<br>" +
                                   "This is also used for mouse wheel seeking, when mouse is over the progress bar.")
            }
        }

        // Seek Big Step
        Label {
            text: KI18n.i18nc("@label:spinbox", "Seek big step")
            Layout.alignment: Qt.AlignRight
        }

        RowLayout {
            SpinBox {
                id: seekBigStep
                editable: true
                from: 0
                to: 100
                value: PlaybackSettings.seekBigStep
                onValueModified: {
                    PlaybackSettings.seekBigStep = seekBigStep.value
                    PlaybackSettings.save()
                }
            }

            ToolTipButton {
                toolTipText: KI18n.i18nc("@info:tooltip seek big step setting",
                                   "How much to seek when triggering the corresponding action.")
            }
        }

        Label {
            text: KI18n.i18nc("@label", "Hardware decoding")
            Layout.alignment: Qt.AlignRight
        }

        RowLayout {
            ComboBox {
                id: hwDecodingComboBox

                textRole: "label"
                model: [
                    { key: "disabled", label: KI18n.i18nc("@item:inlistbox hardware decoding", "Disabled") },
                    { key: "auto", label: KI18n.i18nc("@item:inlistbox hardware decoding", "Automatic") },
                    { key: "d3d11va", label: KI18n.i18nc("@item:inlistbox hardware decoding", "Direct3D 11 (D3D11VA)") },
                    { key: "dxva2", label: KI18n.i18nc("@item:inlistbox hardware decoding", "DirectX Video Acceleration (DXVA2)") },
                ]

                onActivated: function(index) {
                    PlaybackSettings.hWDecoding = model[index].key
                    PlaybackSettings.save()
                }

                Component.onCompleted: {
                    // Older builds stored "no" for disabled; accept both.
                    let key = PlaybackSettings.hWDecoding
                    if (key === "no") {
                        key = "disabled"
                    }
                    for (let i = 0; i < model.length; ++i) {
                        if (model[i].key === key) {
                            currentIndex = i
                            break
                        }
                    }
                }
            }

            ToolTipButton {
                toolTipWidth: 450
                toolTipHeight: 300
                toolTipText: KI18n.i18nc("@info:tooltip hardware decoding setting",
                                   "Specify the hardware video decoding API that should be used if possible. " +
                                   "Whether hardware decoding is actually done depends on the video codec. " +
                                   "If hardware decoding is not possible, VLC falls back to software decoding.<br><br>" +
                                   "<ul><li><strong>Automatic</strong> uses Direct3D 11 video decoding when the GPU and codec support it, " +
                                   "then DXVA2 and finally software decoding.</li>" +
                                   "<li><strong>Direct3D 11 (D3D11VA)</strong> is the modern Windows hardware decoder and works with " +
                                   "NVIDIA, AMD and Intel GPUs.</li>" +
                                   "<li><strong>DXVA2</strong> is the older DirectX 9 hardware decoder.</li>" +
                                   "</ul>" +
                                   "<br><br>" +
                                   "The change is applied the next time a file is opened.")
            }
        }

        Item { Layout.preferredWidth: 1 }

        CheckBox {
            id: loadLastPlayedFileCheckBox

            text: KI18n.i18nc("@option:check", "Open last played file on startup")
            checked: PlaybackSettings.openLastPlayedFile
            onClicked: {
                PlaybackSettings.openLastPlayedFile = checked
                PlaybackSettings.save()
            }

            ToolTip {
                text: KI18n.i18nc("@info:tooltip open last played file setting",
                            "On startup it opens the file that was playing when the application was closed.")
                delay: RunaplayerApp.isAltKeyPressed ? 0 : Kirigami.Units.toolTipDelay
                visible: loadLastPlayedFileCheckBox.hovered
                         && (GeneralSettings.showExplanatoryToolTips || RunaplayerApp.isAltKeyPressed)
            }
        }

        Item { Layout.preferredWidth: 1 }

        CheckBox {
            id: pauseOnMinimizeCheckBox

            text: KI18n.i18nc("@option:check", "Pause on minimize")
            checked: PlaybackSettings.pauseWhileMinimized
            onClicked: {
                PlaybackSettings.pauseWhileMinimized = checked
                PlaybackSettings.save()
            }

            ToolTip {
                text: KI18n.i18nc("@info:tooltip pause on minimize setting",
                            "Pauses the player while the window is minimized, playback resumes when restored.")
                delay: RunaplayerApp.isAltKeyPressed ? 0 : Kirigami.Units.toolTipDelay
                visible: pauseOnMinimizeCheckBox.hovered
                         && (GeneralSettings.showExplanatoryToolTips || RunaplayerApp.isAltKeyPressed)
            }
        }

        // ------------------------------------
        // Playback position
        // ------------------------------------

        Kirigami.ListSectionHeader {
            text: KI18n.i18nc("@title", "Playback position")
            Layout.columnSpan: 2
            Layout.fillWidth: true
        }

        Item { Layout.preferredWidth: 1 }

        CheckBox {
            id: saveFilePositionCheckBox

            text: KI18n.i18nc("@option:check", "Restore playback position")
            checked: PlaybackSettings.restoreFilePosition
            onClicked: {
                PlaybackSettings.restoreFilePosition = checked
                PlaybackSettings.save()
            }
            ToolTip {
                text: KI18n.i18ncp("@info:tooltip save playback position",
                             // singular
                             "Saves the file position during playback, opening the same file again will seek to the saved position.\n"
                             +"Position is saved every %1 second, except for the last 10 seconds of the video.",
                             // plural
                             "Saves the file position during playback, opening the same file again will seek to the saved position.\n"
                             +"Position is saved every %1 seconds, except for the last 10 seconds of the video.",
                             timePositionSaveInterval.value)
                delay: RunaplayerApp.isAltKeyPressed ? 0 : Kirigami.Units.toolTipDelay
                visible: saveFilePositionCheckBox.hovered
                         && (GeneralSettings.showExplanatoryToolTips || RunaplayerApp.isAltKeyPressed)
            }
        }

        Item { Layout.preferredWidth: 1 }

        CheckBox {
            id: playOnResumeCheckBox

            text: KI18n.i18nc("@option:check", "Start playing")
            checked: PlaybackSettings.playOnResume
            enabled: saveFilePositionCheckBox.checked
            onClicked: {
                PlaybackSettings.playOnResume = checked
                PlaybackSettings.save()
            }

            ToolTip {
                text: KI18n.i18nc("@info:tooltip start playing setting",
                            "The file will be playing after restoring the playback position")
                delay: RunaplayerApp.isAltKeyPressed ? 0 : Kirigami.Units.toolTipDelay
                visible: playOnResumeCheckBox.hovered
                         && (GeneralSettings.showExplanatoryToolTips || RunaplayerApp.isAltKeyPressed)
            }
        }

        Label {
            text: KI18n.i18nc("@label:spinbox when to save position", "Save position")
            Layout.alignment: Qt.AlignRight
        }

        RowLayout {
            enabled: saveFilePositionCheckBox.checked
            SpinBox {
                id: timePositionSaving
                from: 0
                to: 9999
                value: PlaybackSettings.minDurationToSavePosition

                onValueModified: {
                    PlaybackSettings.minDurationToSavePosition = value
                    PlaybackSettings.save()
                }
            }

            Label {
                text: {
                    if (timePositionSaving.value === 0) {
                        return KI18n.i18nc("@info when to save position", "for any duration")
                    } else {
                        return KI18n.i18ncp("@info when to save position",
                                      "if duration is longer than %1 minute",
                                      "if duration is longer than %1 minutes",
                                      timePositionSaving.value)
                    }
                }
                elide: Text.ElideRight
            }
        }

        Item { Layout.preferredWidth: 1 }

        RowLayout {
            enabled: saveFilePositionCheckBox.checked
            SpinBox {
                id: timePositionSaveInterval
                from: 1
                to: 9999
                value: PlaybackSettings.savePositionInterval

                onValueModified: {
                    PlaybackSettings.savePositionInterval = value
                    PlaybackSettings.save()
                }
            }

            LabelWithTooltip {
                text: KI18n.i18ncp("@info:tooltip how often to save position",
                             "every %1 second",
                             "every %1 seconds",
                             timePositionSaveInterval.value)
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
        }

        // ------------------------------------
        // Chapters
        // ------------------------------------

        Kirigami.ListSectionHeader {
            text: KI18n.i18nc("@title", "Chapters")
            Layout.columnSpan: 2
            Layout.fillWidth: true
        }

        Item { Layout.preferredWidth: 1 }

        CheckBox {
            id: skipChaptersCheckBox
            text: KI18n.i18nc("@option:check", "Skip chapters")
            checked: PlaybackSettings.skipChapters
            onClicked: {
                PlaybackSettings.skipChapters = checked
                PlaybackSettings.save()
            }

            ToolTip.text: KI18n.i18nc("@info:tooltip skip chapters setting",
                                "When enabled it automatically skips chapters containing certain words/characters.")
            ToolTip.visible: hovered
            ToolTip.delay: 700
        }

        Label {
            text: KI18n.i18nc("@label:textbox", "Keywords")
            enabled: skipChaptersCheckBox.checked
            Layout.alignment: Qt.AlignRight
        }

        TextField {
            id: chaptersToSkip

            text: PlaybackSettings.chaptersToSkip
            placeholderText: KI18n.i18nc("placeholder text", "op, ed, chapter 1")
            enabled: skipChaptersCheckBox.checked
            Layout.fillWidth: true
            onEditingFinished: save()

            ToolTip.text: KI18n.i18nc("@info:tooltip skip words setting",
                                "Skip chapters containing these words. Comma separated list. " +
                                "The match is not exact, meaning <strong>op</strong> will match words containing it like <strong><u>op</u>ening</strong>.")
            ToolTip.visible: hovered
            ToolTip.delay: 700

            Connections {
                target: root
                function onSave() {
                    chaptersToSkip.save()
                }
            }

            function save() : void {
                PlaybackSettings.chaptersToSkip = text
                PlaybackSettings.save()
            }
        }


        // ------------------------------------
        // Youtube-dl format settings
        // ------------------------------------

        Kirigami.ListSectionHeader {
            text: KI18n.i18nc("@title", "Youtube-dl")
            Layout.columnSpan: 2
            Layout.fillWidth: true
        }

        Label {
            text: KI18n.i18nc("@label", "Format selection")
            Layout.alignment: Qt.AlignRight
        }

        ComboBox {
            id: ytdlFormatComboBox

            textRole: "text"
            valueRole: "value"
            model: ListModel {
                id: formatModel
            }

            onActivated: function(index) {
                if (index === 0) {
                    PlaybackSettings.ytdlFormat = PlaybackSettings.ytdlFormatCustom
                } else {
                    PlaybackSettings.ytdlFormat = ytdlFormatComboBox.valueAt(currentIndex)
                }

                PlaybackSettings.save()
            }

            Component.onCompleted: {
                const customSelection = {
                    text: KI18n.i18nc("@item:listbox the custom youtube-dl format selection", "Custom"),
                    value: ""
                }
                formatModel.append(customSelection)

                const defaultSelection = {
                    text: KI18n.i18nc("@item:listbox the default youtube-dl format selection", "Default"),
                    value: "bestvideo+bestaudio/best"
                }
                formatModel.append(defaultSelection)

                formatModel.append({ text: "2160", value: "bestvideo[height<=2160]+bestaudio/best" })
                formatModel.append({ text: "1440", value: "bestvideo[height<=1440]+bestaudio/best" })
                formatModel.append({ text: "1080", value: "bestvideo[height<=1080]+bestaudio/best" })
                formatModel.append({ text: "720",  value: "bestvideo[height<=720]+bestaudio/best" })
                formatModel.append({ text: "480",  value: "bestvideo[height<=480]+bestaudio/best" })

                currentIndex = hIndexOfValue(PlaybackSettings.ytdlFormat)
            }

            ToolTip.text: KI18n.i18nc("@info:tooltip format selection setting",
                                "Selects a video source that is closest to the selected format.")
            ToolTip.visible: hovered
            ToolTip.delay: 700

            function hIndexOfValue(value) : int {
                switch(value) {
                case "bestvideo+bestaudio/best":
                    return 1
                case "bestvideo[height<=2160]+bestaudio/best":
                    return 2
                case "bestvideo[height<=1440]+bestaudio/best":
                    return 3
                case "bestvideo[height<=1080]+bestaudio/best":
                    return 4
                case "bestvideo[height<=720]+bestaudio/best":
                    return 5
                case "bestvideo[height<=480]+bestaudio/best":
                    return 6
                }
                return 0
            }
        }

        Item { Layout.preferredWidth: 1 }

        TextField {
            id: ytdlCustomFormatField

            text: PlaybackSettings.ytdlFormatCustom
            visible: ytdlFormatComboBox.currentIndex === 0
            placeholderText: "bestvideo+bestaudio/best"

            Layout.fillWidth: true

            onTextChanged: {
                PlaybackSettings.ytdlFormatCustom = ytdlCustomFormatField.text
                PlaybackSettings.ytdlFormat = ytdlCustomFormatField.text
                PlaybackSettings.save()
            }

            Connections {
                target: root
                function onSave() {
                    PlaybackSettings.ytdlFormatCustom = ytdlCustomFormatField.text
                    PlaybackSettings.save()
                }
            }
        }

        Kirigami.SelectableLabel {
            text: PlaybackSettings.ytdlFormat
            visible: ytdlFormatComboBox.currentIndex > 0

            Layout.fillWidth: true
        }

        // ------------------------------------
        // END - Youtube-dl format settings
        // ------------------------------------

        Item {
            Layout.preferredWidth: Kirigami.Units.gridUnit
            Layout.preferredHeight: Kirigami.Units.gridUnit
        }
    }
}
