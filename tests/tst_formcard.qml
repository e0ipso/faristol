import QtQuick
import QtTest
import org.kde.kirigamiaddons.formcard as FormCard

// The settings and form dialogs use the kirigami-addons FormCard QML module (JOPL-0166).
// This test fails at import time when the module is missing.
TestCase {
    name: "FormCard"
    when: windowShown
    width: 400
    height: 300

    Component {
        id: cardComponent

        FormCard.FormCard {
            width: 300

            FormCard.FormTextDelegate {
                objectName: "formcardText"
                text: "Faristol"
            }
        }
    }

    function test_formCardInstantiates() {
        const card = createTemporaryObject(cardComponent, this)
        verify(card, "FormCard.FormCard should instantiate")
        const text = findChild(card, "formcardText")
        verify(text, "the FormCard should hold its delegate")
        compare(text.text, "Faristol")
        verify(card.implicitHeight > 0, "the FormCard should lay out its delegate")
    }
}
