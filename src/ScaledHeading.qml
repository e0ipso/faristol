import QtQuick
import org.kde.kirigami as K
import com.canpicasoft.faristol.markdown

// A Kirigami heading at the text size that Configure Faristol sets (issue #71). Kirigami sizes a
// heading as a share of its theme font, and that font can already include the text size, so the
// share is applied to the desktop font at the text size. The shares are Kirigami's Heading ones.
// A hidden Kirigami heading cannot give them: as a child it takes this heading's font and loops,
// and without a parent it misses theme changes.
K.Heading {
    id: heading
    readonly property real levelShare: [1, 1.35, 1.2, 1.15, 1.1][level] ?? 1
    font.pointSize: TextScale.desktopFont.pointSize * levelShare * TextScale.factor
}
