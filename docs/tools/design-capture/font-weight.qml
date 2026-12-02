// Prints the effective KDE desktop and fixed font weights for capture.sh.
import QtQuick
import QtTest
import org.kde.kirigami as Kirigami

TestCase {
    name: "FontWeight"

    function test_weights() {
        console.log("font-weights\t" + Kirigami.Theme.defaultFont.weight + "\t" + Kirigami.Theme.fixedWidthFont.weight)
    }
}
