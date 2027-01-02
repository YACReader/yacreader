import QtQuick 2.15

import QtQuick.Controls 2.15
import QtQuick.Layouts 1.12

import com.yacreader.ComicInfo 1.0


Rectangle {
    color : "transparent"
    id: mainContainer

    height: info.height + 2 * topMargin

    property string infoColor: infoMetadataTextColor
    property font infoFont: Qt.font({

                                        family: "Arial",
                                        pixelSize: 14
                                    });

    property int topMargin : 27

    property bool compact : width <= 650

    RowLayout
    {
        id:main_layout
        anchors.fill: parent

        //READ------------------------------------------------------------
        ColumnLayout
        {
            Layout.topMargin: topMargin
            Layout.maximumWidth: 61
            Layout.fillHeight: true
            id: readStatus

            Layout.alignment: Qt.AlignTop |
                              Qt.AlignHCenter

            Rectangle {
                color: "transparent"
                width:  61
                height: 24

                InfoTick {
                    x: 27
                    y: 5

                    read: comicInfo ? comicInfo.read ?? false : false
                    enabled: comicInfo ? comicInfo.canSetReadState ?? true : true

                    onReadChangedByUser: {
                        comicInfo.read = read;
                        comicInfoHelper.setRead(comic_info_index, read);
                    }
                }
            }

            visible: !mainContainer.compact
        }

        //INFO------------------------------------------------------------
        ColumnLayout
        {
            id: info
            //width: parent.width
            //Layout.fillWidth: true

            Layout.alignment: Qt.AlignTop |
                              Qt.AlignLeft

            Layout.maximumWidth: mainContainer.compact ? mainContainer.width : 960

            Layout.leftMargin: mainContainer.compact ? 30 : 0

            RowLayout
            {
                Layout.topMargin: topMargin

                InfoTick {
                    Layout.alignment: Qt.AlignTop | Qt.AlignLeft
                    Layout.topMargin: 5

                    read: comicInfo ? comicInfo.read ?? false : false
                    enabled: comicInfo ? comicInfo.canSetReadState ?? true : true

                    onReadChangedByUser: {
                        comicInfo.read = read;
                        comicInfoHelper.setRead(comic_info_index, read);
                    }
                }

                Item {
                    Layout.fillWidth: true
                }

                InfoFavorites {
                    Layout.topMargin: 2
                    Layout.rightMargin: 17
                    Layout.alignment: Qt.AlignTop

                    active: comicInfo ? comicInfo.isFavorite ?? false : false
                    enabled: comicInfo ? comicInfo.available ?? true : true

                    onActiveChangedByUser: {
                        if(active)
                            comicInfoHelper.addToFavorites(comic_info_index);
                        else
                            comicInfoHelper.removeFromFavorites(comic_info_index);

                        comicInfo.isFavorite = active;
                    }
                }

                InfoRating {
                    Layout.alignment: Qt.AlignTop
                    Layout.rightMargin: 30
                    rating: comicInfo ? comicInfo.rating ?? 0 : 0
                    enabled: comicInfo ? comicInfo.canSetReadState ?? true : true

                    onRatingChangedByUser: {
                        comicInfo.rating = rating;
                        comicInfoHelper.rate(comic_info_index, rating);
                    }
                }

                visible: mainContainer.compact
            }

            RowLayout
            {
                Text {
                    Layout.topMargin: mainContainer.compact ? 18 : topMargin
                    Layout.fillWidth: true
                    Layout.rightMargin: mainContainer.compact ? 30 : 0

                    id: title

                    color: infoTextColor
                    font.family: "Arial"
                    font.bold: true
                    font.pixelSize: mainContainer.compact ? 18 : 21;
                    wrapMode: Text.WordWrap

                    text: comic ? comic.getFullTitleOrFileName() ?? "" : ""
                }

                RowLayout
                {
                    visible: !mainContainer.compact

                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: topMargin

                    InfoFavorites {
                        Layout.topMargin: 1
                        Layout.rightMargin: 17
                        Layout.alignment: Qt.AlignTop

                        active: comicInfo ? comicInfo.isFavorite ?? false : false
                        enabled: comicInfo ? comicInfo.available ?? true : true

                        onActiveChangedByUser: {
                            if(active)
                                comicInfoHelper.addToFavorites(comic_info_index);
                            else
                                comicInfoHelper.removeFromFavorites(comic_info_index);

                            comicInfo.isFavorite = active;
                        }
                    }

                    InfoRating {
                        Layout.alignment: Qt.AlignTop
                        Layout.rightMargin: 30
                        rating: comicInfo ? comicInfo.rating ?? 0 : 0
                    enabled: comicInfo ? comicInfo.canSetReadState ?? true : true

                        onRatingChangedByUser: {
                            comicInfo.rating = rating;
                            comicInfoHelper.rate(comic_info_index, rating);
                        }
                    }
                }
            }

            Flow {
                spacing: 0

                Layout.fillWidth: true
                Text {
                    id: volume
                    color: infoColor
                    font: mainContainer.infoFont
                    text: comicInfo ? comicInfo.volume ?? "" : ""
                    rightPadding: 20
                    visible: comicInfo ? comicInfo.volume ?? false : false
                }

                Text {
                    id: numbering
                    color: infoColor
                    font: mainContainer.infoFont
                    text: (comicInfo ? comicInfo.number ?? "" : "") + "/" + (comicInfo ? comicInfo.count ?? "" : "")
                    rightPadding: 20
                    visible : comicInfo ? comicInfo.number ?? false : false
                }

                Text {
                    id: arc
                    color: infoColor
                    font: mainContainer.infoFont
                    text: comicInfo ? comicInfo.getStoryArcInfoString() : ""
                    rightPadding: 20
                    visible : comicInfo ? comicInfo.getStoryArcInfoString().length : false
                }

                Text {
                    id: alternate
                    color: infoColor
                    font: mainContainer.infoFont
                    text: comicInfo ? comicInfo.getAlternateSeriesString() : ""
                    rightPadding: 20
                    visible : comicInfo ? comicInfo.getAlternateSeriesString().length : false
                }

                Text {
                    id: seriesGroup
                    color: infoColor
                    font: mainContainer.infoFont
                    text: comicInfo ? comicInfo.seriesGroup ?? "" : ""
                    rightPadding: 20
                    visible: comicInfo ? comicInfo.seriesGroup ?? false : false
                }

                Text {
                    id: genre
                    color: infoColor
                    font: mainContainer.infoFont
                    text: comicInfo ? comicInfo.genere ?? "" : ""
                    rightPadding: 20
                    visible: comicInfo ? comicInfo.genere ?? false : false
                }

                Text {
                    id: date
                    color: infoColor
                    font: mainContainer.infoFont
                    text: comicInfo ? comicInfo.date ?? "" : ""
                    rightPadding: 20
                    visible: comicInfo ? comicInfo.date ?? false : false
                }

                Text {
                    id: pages
                    color: infoColor
                    font: mainContainer.infoFont
                    text: comicInfo ? comicInfo.numPages ?? "" : "" + " pages"
                    rightPadding: 20
                    visible: comicInfo ? comicInfo.numPages ?? false : false
                }

                Text {
                    id: showInComicVine
                    font: mainContainer.infoFont
                    color: themeLinkColor
                    readonly property string webValue: String(comicInfo && comicInfo.comicVineID ? comicInfo.comicVineID : "").trim()
                    readonly property bool isComicVine: /^\d+$/.test(webValue)
                    text: isComicVine ? "Show in Comic Vine" : "Web URL"
                    visible: isComicVine || /^https?:/i.test(webValue)
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            Qt.openUrlExternally(showInComicVine.isComicVine ? "http://www.comicvine.com/comic/4000-%1/".arg(showInComicVine.webValue) : showInComicVine.webValue.split(/\s+/).pop());
                        }
                    }
                }
            }

            Text {
                Layout.topMargin: 22
                Layout.rightMargin: 30
                Layout.bottomMargin: 5
                Layout.fillWidth: true

                id: sinopsis
                color: infoTextColor
                font.family: "Arial"
                font.pixelSize: 15
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignJustify
                text: '<html><head><style>a { color: ' + themeLinkColorStr + '; text-decoration: none; }</style></head><body>' + (comicInfo ? comicInfo.synopsis ?? "" : "") + '</body></html>'
                visible: comicInfo ? comicInfo.synopsis ?? false : false
                textFormat: Text.RichText
            }

            Text {
                Layout.topMargin: 25
                Layout.bottomMargin: 5

                id: characters_title
                color: infoTextColor
                font.family: "Arial"
                font.pixelSize: 18
                font.bold: true

                text: qsTr("Characters")

                visible: comicInfo ? comicInfo.getCharacters().length > 0 : false
            }

            Flow {
                Layout.fillWidth: true
                spacing: 20
                Repeater {
                    id: characters
                    model: comicInfo ? comicInfo.getCharacters().length : null

                    Text {
                        color: infoTextColor
                        font.family: "Arial"
                        font.pixelSize: 15

                        text: comicInfo ? comicInfo.getCharacters()[index] : ""
                    }
                }
            }

            Text {
                Layout.topMargin: 25
                Layout.bottomMargin: 5

                id: main_character_or_team_title
                color: infoTextColor
                font.family: "Arial"
                font.pixelSize: 18
                font.bold: true

                text: qsTr("Main character or team")

                visible: comicInfo && comicInfo.mainCharacterOrTeam ? comicInfo.mainCharacterOrTeam.length > 0 : false
            }

            Text {
                color: infoTextColor
                font.family: "Arial"
                font.pixelSize: 15

                text: comicInfo && comicInfo.mainCharacterOrTeam ? comicInfo.mainCharacterOrTeam : ""

                visible: comicInfo && comicInfo.mainCharacterOrTeam ? comicInfo.mainCharacterOrTeam.length > 0 : false
            }

            Text {
                Layout.topMargin: 25
                Layout.bottomMargin: 5

                id: teams_title
                color: infoTextColor
                font.family: "Arial"
                font.pixelSize: 18
                font.bold: true

                text: qsTr("Teams")

                visible: comicInfo ? comicInfo.getTeams().length > 0 : false
            }



            Flow {
                Layout.fillWidth: true
                spacing: 20
                Repeater {
                    id: teams
                    model: comicInfo ? comicInfo.getTeams().length : null

                    Text {
                        color: infoTextColor
                        font.family: "Arial"
                        font.pixelSize: 15

                        text: comicInfo ? comicInfo.getTeams()[index] : ""
                    }
                }
            }

            Text {
                Layout.topMargin: 25
                Layout.bottomMargin: 5

                id: locations_title
                color: infoTextColor
                font.family: "Arial"
                font.pixelSize: 18
                font.bold: true

                text: qsTr("Locations")

                visible: comicInfo ? comicInfo.getLocations().length > 0 : false
            }

            Flow {
                Layout.fillWidth: true
                spacing: 20
                Repeater {
                    id: locations
                    model: comicInfo ? comicInfo.getLocations().length : null

                    Text {
                        color: infoTextColor
                        font.family: "Arial"
                        font.pixelSize: 15

                        text: comicInfo ? comicInfo.getLocations()[index] : ""
                    }
                }
            }

            Text {
                Layout.topMargin: 25
                Layout.bottomMargin: 5

                id: authors_title
                color: infoTextColor
                font.family: "Arial"
                font.pixelSize: 18
                font.bold: true

                text: qsTr("Authors")

                visible: comicInfo ? (comicInfo.getWriters().length +
                                      comicInfo.getPencillers().length +
                                      comicInfo.getInkers().length +
                                      comicInfo.getColorists().length +
                                      comicInfo.getLetterers().length +
                                      comicInfo.getCoverArtists().length +
                                      comicInfo.getEditors().length +
                                      comicInfo.getImprint().length > 0) : false
            }

            Flow {
                Layout.fillWidth: true
                spacing: 20
                Repeater {
                    id: writers
                    model: comicInfo ? comicInfo.getWriters().length : null
                    Column{
                        Text {
                            color: infoTextColor
                            font.family: "Arial"
                            font.pixelSize: 15

                            text: comicInfo ? comicInfo.getWriters()[index] : ""
                        }

                        Text {
                            color: infoMetadataTextColor
                            font.family: "Arial"
                            font.pixelSize: 13
                            font.italic: true
                            text: qsTr("writer")
                        }
                    }
                }

                Repeater {
                    id: pencilllers
                    model: comicInfo ? comicInfo.getPencillers().length : null
                    Column{
                        Text {
                            color: infoTextColor
                            font.family: "Arial"
                            font.pixelSize: 15

                            text: comicInfo ? comicInfo.getPencillers()[index] : ""
                        }

                        Text {
                            color: infoMetadataTextColor
                            font.family: "Arial"
                            font.pixelSize: 13
                            font.italic: true
                            text: qsTr("penciller")
                        }
                    }
                }

                Repeater {
                    id: inkers
                    model: comicInfo ? comicInfo.getInkers().length : null
                    Column{
                        Text {
                            color: infoTextColor
                            font.family: "Arial"
                            font.pixelSize: 15

                            text: comicInfo ? comicInfo.getInkers()[index] : ""
                        }

                        Text {
                            color: infoMetadataTextColor
                            font.family: "Arial"
                            font.pixelSize: 13
                            font.italic: true
                            text: qsTr("inker")
                        }
                    }
                }

                Repeater {
                    id: colorist
                    model: comicInfo ? comicInfo.getColorists().length : null
                    Column{
                        Text {
                            color: infoTextColor
                            font.family: "Arial"
                            font.pixelSize: 15

                            text: comicInfo ? comicInfo.getColorists()[index] : ""
                        }

                        Text {
                            color: infoMetadataTextColor
                            font.family: "Arial"
                            font.pixelSize: 13
                            font.italic: true
                            text: qsTr("colorist")
                        }
                    }
                }

                Repeater {
                    id: letterers
                    model: comicInfo ? comicInfo.getLetterers().length : null
                    Column{
                        Text {
                            color: infoTextColor
                            font.family: "Arial"
                            font.pixelSize: 15

                            text: comicInfo ? comicInfo.getLetterers()[index] : ""
                        }

                        Text {
                            color: infoMetadataTextColor
                            font.family: "Arial"
                            font.pixelSize: 13
                            font.italic: true
                            text: qsTr("letterer")
                        }
                    }
                }

                Repeater {
                    id: cover_artist
                    model: comicInfo ? comicInfo.getCoverArtists().length : null
                    Column{
                        Text {
                            color: infoTextColor
                            font.family: "Arial"
                            font.pixelSize: 15

                            text: comicInfo ? comicInfo.getCoverArtists()[index] : ""
                        }

                        Text {
                            color: infoMetadataTextColor
                            font.family: "Arial"
                            font.pixelSize: 13
                            font.italic: true
                            text: qsTr("cover artist")
                        }
                    }
                }

                Repeater {
                    id: editors
                    model: comicInfo ? comicInfo.getEditors().length : null
                    Column{
                        Text {
                            color: infoTextColor
                            font.family: "Arial"
                            font.pixelSize: 15

                            text: comicInfo ? comicInfo.getEditors()[index] : ""
                        }

                        Text {
                            color: infoMetadataTextColor
                            font.family: "Arial"
                            font.pixelSize: 13
                            font.italic: true
                            text: qsTr("editor")
                        }
                    }
                }

                Repeater {
                    id: imprint
                    model: comicInfo ? comicInfo.getImprint().length : null
                    Column{
                        Text {
                            color: infoTextColor
                            font.family: "Arial"
                            font.pixelSize: 15

                            text: comicInfo ? comicInfo.getImprint()[index] : ""
                        }

                        Text {
                            color: infoMetadataTextColor
                            font.family: "Arial"
                            font.pixelSize: 13
                            font.italic: true
                            text: qsTr("imprint")
                        }
                    }
                }
            }

            Text {
                Layout.topMargin: 25

                id: publisher_title
                color: infoTextColor
                font.family: "Arial"
                font.pixelSize: 18
                font.bold: true

                text: qsTr("Publisher")

                visible: publisher.visible || format.visible || color.visible || age_rating.visible
            }

            Flow {
                Layout.fillWidth: true
                spacing: 20

                Text {
                    id: publisher

                    color: infoTextColor
                    font.family: "Arial"
                    font.pixelSize: 15

                    text: comicInfo ? comicInfo.publisher ?? "" : ""

                    visible: comicInfo ? comicInfo.publisher ?? false : false
                }

                Text {
                    id: format

                    color: infoTextColor
                    font.family: "Arial"
                    font.pixelSize: 15

                    text: comicInfo ? comicInfo.format ?? "" : ""

                    visible: comicInfo ? comicInfo.format ?? false : false
                }

                Text {
                    id: type

                    color: infoTextColor
                    font.family: "Arial"
                    font.pixelSize: 15

                    text: comicInfo ? comicInfo.getTypeString() : ""

                    visible: comicInfo ? comicInfo.getTypeString() : false
                }

                Text {
                    id: color

                    color: infoTextColor
                    font.family: "Arial"
                    font.pixelSize: 15

                    text: (comicInfo ? comicInfo.color : false) ? qsTr("color") : qsTr("b/w")

                    visible: comicInfo ? comicInfo.color ?? false : false
                }

                Text {
                    id: language

                    color: infoTextColor
                    font.family: "Arial"
                    font.pixelSize: 15

                    text: comicInfo && comicInfo.languageISO ? comicInfo.languageISO : ""

                    visible: comicInfo && comicInfo.languageISO ? comicInfo.languageISO.length > 0 ?? false : false
                }

                Text {
                    id: age_rating

                    color: infoTextColor
                    font.family: "Arial"
                    font.pixelSize: 15

                    text: comicInfo ? comicInfo.ageRating ?? "" : ""

                    visible: comicInfo ? comicInfo.ageRating ?? false : false
                }
            }
        }

        Item {
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 0
        }
    }
}
