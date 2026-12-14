#include "valuehandler.h"
#include "tools/capturetool.h"
#include "utils/confighandler.h"
#include "utils/screengrabber.h"
#include "widgets/colorpickerwidget.h"

#include <QColor>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageWriter>
#include <QKeySequence>
#include <QRegularExpression>
#include <QScreen>
#include <QSet>
#include <QStandardPaths>
#include <QVariant>

// VALUE HANDLER

QVariant ValueHandler::value(const QVariant& val)
{
    if (!val.isValid() || !check(val)) {
        return fallback();
    } else {
        return process(val);
    }
}

QVariant ValueHandler::fallback()
{
    return {};
}

QVariant ValueHandler::representation(const QVariant& val)
{
    return val.toString();
}

QString ValueHandler::expected()
{
    return {};
}

QVariant ValueHandler::process(const QVariant& val)
{
    return val;
}

// BOOL

Bool::Bool(bool def)
  : m_def(def)
{}

bool Bool::check(const QVariant& val)
{
    QString str = val.toString();
    if (str != "true" && str != "false") {
        return false;
    }
    return true;
}

QVariant Bool::fallback()
{
    return m_def;
}

QString Bool::expected()
{
    return QStringLiteral("true or false");
}

// STRING

String::String(QString def)
  : m_def(std::move(def))
{}

bool String::check(const QVariant&)
{
    return true;
}

QVariant String::fallback()
{
    return m_def;
}

QString String::expected()
{
    return QStringLiteral("string");
}

// COLOR

Color::Color(QColor def)
  : m_def(std::move(def))
{}

bool Color::check(const QVariant& val)
{
    QString str = val.toString();
#if QT_VERSION < QT_VERSION_CHECK(6, 4, 0)
    bool validColor = QColor::isValidColor(str);
#else
    bool validColor = QColor::isValidColorName(str);
#endif
    // Disable #RGB, #RRRGGGBBB and #RRRRGGGGBBBB formats that QColor supports
    return validColor &&
           (str[0] != '#' ||
            (str.length() != 4 && str.length() != 10 && str.length() != 13));
}

QVariant Color::process(const QVariant& val)
{
    QString str = val.toString();
    QColor color(str);
    if (str.length() == 9 && str[0] == '#') {
        // Convert #RRGGBBAA (flameshot) to #AARRGGBB (QColor)
        int blue = color.blue();
        color.setBlue(color.green());
        color.setGreen(color.red());
        color.setRed(color.alpha());
        color.setAlpha(blue);
    }
    return color;
}

QVariant Color::fallback()
{
    return m_def;
}

QVariant Color::representation(const QVariant& val)
{
    // Audit: the old code stringified the value first (QColor -> "#rrggbb",
    // 7 chars), so the 9-char #AARRGGBB rotation below could never fire
    // for a QColor input and any non-opaque color silently lost its alpha
    // when written to the config file. Read the color directly instead.
    // Audit (review D4): only a typed QColor takes the rotation path. A
    // string/invalid input is returned untouched so the setValue write
    // gate (check(representation(v))) rejects garbage instead of the
    // rotation laundering it into a plausible-looking color name.
    QColor color = val.value<QColor>();
    if (!color.isValid()) {
        return val.toString();
    }
    if (color.alpha() != 0xff) {
        // Convert #AARRGGBB (QColor) to #RRGGBBAA (flameshot), the exact
        // inverse of process().
        return QStringLiteral("#%1%2%3%4")
          .arg(color.red(), 2, 16, QLatin1Char('0'))
          .arg(color.green(), 2, 16, QLatin1Char('0'))
          .arg(color.blue(), 2, 16, QLatin1Char('0'))
          .arg(color.alpha(), 2, 16, QLatin1Char('0'));
    }
    return color.name();
}

QString Color::expected()
{
    return QStringLiteral("color name or hex value");
}

// BOUNDED INT

BoundedInt::BoundedInt(int min, int max, int def)
  : m_min(min)
  , m_max(max)
  , m_def(def)
{}

bool BoundedInt::check(const QVariant& val)
{
    QString str = val.toString();
    bool conversionOk;
    int num = str.toInt(&conversionOk);
    return conversionOk && m_min <= num && num <= m_max;
}

QVariant BoundedInt::fallback()
{
    return m_def;
}

QString BoundedInt::expected()
{
    return QStringLiteral("number between %1 and %2").arg(m_min).arg(m_max);
}

// LOWER BOUNDED INT

LowerBoundedInt::LowerBoundedInt(int min, int def)
  : m_min(min)
  , m_def(def)
{}

bool LowerBoundedInt::check(const QVariant& val)
{
    QString str = val.toString();
    bool conversionOk;
    int num = str.toInt(&conversionOk);
    return conversionOk && num >= m_min;
}

QVariant LowerBoundedInt::fallback()
{
    return m_def;
}

QString LowerBoundedInt::expected()
{
    return QStringLiteral("number >= %1").arg(m_min);
}

// KEY SEQUENCE

KeySequence::KeySequence(const QKeySequence& fallback)
  : m_fallback(fallback)
{}

bool KeySequence::check(const QVariant& val)
{
    QString str = val.toString();
    if (!str.isEmpty() && QKeySequence(str).toString().isEmpty()) {
        return false;
    }
    return true;
}

QVariant KeySequence::fallback()
{
    return process(m_fallback);
}

QString KeySequence::expected()
{
    return QStringLiteral("keyboard shortcut");
}

QVariant KeySequence::representation(const QVariant& val)
{
    QString str(val.toString());
    if (QKeySequence(str) == QKeySequence(Qt::Key_Return)) {
        return QStringLiteral("Enter");
    }
    return str;
}

QVariant KeySequence::process(const QVariant& val)
{
    QString str(val.toString());
    if (str == "Enter") {
        return QKeySequence(Qt::Key_Return).toString();
    }
    if (str.length() > 0) {
        // Make the "main" key in sequence (last one) lower-case.
        str[str.length() - 1] = str[str.length() - 1].toLower();
    }
    return str;
}

// EXISTING DIR

bool ExistingDir::check(const QVariant& val)
{
    if (!val.canConvert<QString>() || val.toString().isEmpty()) {
        return false;
    }
    QFileInfo info(val.toString());
    return info.isDir() && info.exists();
}

QVariant ExistingDir::fallback()
{
    using SP = QStandardPaths;
    for (auto location :
         { SP::PicturesLocation, SP::HomeLocation, SP::TempLocation }) {
        QString path = SP::writableLocation(location);
        if (QFileInfo(path).isDir()) {
            return path;
        }
    }
    return {};
}

QString ExistingDir::expected()
{
    return QStringLiteral("existing directory");
}

// FILENAME PATTERN

bool FilenamePattern::check(const QVariant&)
{
    return true;
}

QVariant FilenamePattern::fallback()
{
    return ConfigHandler().filenamePatternDefault();
}

QVariant FilenamePattern::process(const QVariant& val)
{
    QString str = val.toString();
    return !str.isEmpty() ? val : fallback();
}

QString FilenamePattern::expected()
{
    return QStringLiteral("please edit using the GUI");
}

// BUTTON LIST

using BType = CaptureTool::Type;
using BList = QList<CaptureTool::Type>;

bool ButtonList::check(const QVariant& val)
{
    // TODO stop using CTB
    using CTB = CaptureToolButton;
    auto allButtons = CTB::getIterableButtonTypes();
    for (int btn : val.value<QList<int>>()) {
        if (!allButtons.contains(static_cast<BType>(btn))) {
            return false;
        }
    }
    return true;
}

// Helper
void sortButtons(BList& buttons)
{
    std::sort(buttons.begin(), buttons.end(), [](BType a, BType b) {
        return CaptureToolButton::getPriorityByButton(a) <
               CaptureToolButton::getPriorityByButton(b);
    });
}

QVariant ButtonList::process(const QVariant& val)
{
    auto intButtons = val.value<QList<int>>();
    auto buttons = ButtonList::fromIntList(intButtons);
    sortButtons(buttons);
    return QVariant::fromValue(buttons);
}

QVariant ButtonList::fallback()
{
    auto buttons = CaptureToolButton::getIterableButtonTypes();
    buttons.removeOne(CaptureTool::TYPE_SIZEDECREASE);
    buttons.removeOne(CaptureTool::TYPE_SIZEINCREASE);
    sortButtons(buttons);
    return QVariant::fromValue(buttons);
}

QVariant ButtonList::representation(const QVariant& val)
{
    auto intList = toIntList(val.value<BList>());
    normalizeButtons(intList);
    return QVariant::fromValue(intList);
}

QString ButtonList::expected()
{
    return QStringLiteral("please don't edit by hand");
}

QList<CaptureTool::Type> ButtonList::fromIntList(const QList<int>& l)
{
    QList<CaptureTool::Type> buttons;
    buttons.reserve(l.size());
    for (auto const i : l) {
        buttons << static_cast<CaptureTool::Type>(i);
    }
    return buttons;
}

QList<int> ButtonList::toIntList(const QList<CaptureTool::Type>& l)
{
    QList<int> buttons;
    buttons.reserve(l.size());
    for (auto const i : l) {
        buttons << static_cast<int>(i);
    }
    return buttons;
}

bool ButtonList::normalizeButtons(QList<int>& buttons)
{
    QList<int> listTypesInt =
      toIntList(CaptureToolButton::getIterableButtonTypes());

    bool hasChanged = false;
    // Iterate backwards so removing an element does not shift the next one
    // past the index we are about to inspect.
    for (int i = buttons.size() - 1; i >= 0; --i) {
        if (!listTypesInt.contains(buttons.at(i))) {
            buttons.removeAt(i);
            hasChanged = true;
        }
    }
    return hasChanged;
}

// USER COLORS

UserColors::UserColors(int min, int max)
  : m_min(min)
  , m_max(max)
{}

bool UserColors::check(const QVariant& val)
{
    if (!val.isValid()) {
        return false;
    }
    if (!val.canConvert<QStringList>()) {
        return false;
    }
    for (const QString& str : val.toStringList()) {
#if QT_VERSION < QT_VERSION_CHECK(6, 4, 0)
        if (!QColor::isValidColor(str) && str != "picker") {
#else
        if (!QColor::isValidColorName(str) && str != "picker") {
#endif
            return false;
        }
    }

    int sz = val.toStringList().size();

    return sz >= m_min && sz <= m_max;
}

QVariant UserColors::process(const QVariant& val)
{
    QStringList strColors = val.toStringList();
    if (strColors.isEmpty()) {
        return fallback();
    }

    QVector<QColor> colors;
    colors.reserve(strColors.size());

    for (const QString& str : strColors) {
        if (str != "picker") {
            colors.append(QColor(str));
        } else {
            colors.append(QColor());
        }
    }

    return QVariant::fromValue(colors);
}

QVariant UserColors::fallback()
{
    if (ConfigHandler().predefinedColorPaletteLarge()) {
        return QVariant::fromValue(
          ColorPickerWidget::getDefaultLargeColorPalette());
    } else {
        return QVariant::fromValue(
          ColorPickerWidget::getDefaultSmallColorPalette());
    }
}

QString UserColors::expected()
{
    return QStringLiteral(
             "list of colors(min %1 and max %2) separated by comma")
      .arg(m_min - 1)
      .arg(m_max - 1);
}

QVariant UserColors::representation(const QVariant& val)
{
    auto colors = val.value<QVector<QColor>>();

    QStringList strColors;

    for (const auto& col : colors) {
        if (col.isValid()) {
            strColors.append(col.name(QColor::HexRgb));
        } else {
            strColors.append(QStringLiteral("picker"));
        }
    }

    return QVariant::fromValue(strColors);
}

// SET SAVE FILE AS EXTENSION

bool SaveFileExtension::check(const QVariant& val)
{
    if (!val.canConvert<QString>() || val.toString().isEmpty()) {
        return false;
    }

    QString extension = val.toString();

    if (extension.startsWith(".")) {
        extension.remove(0, 1);
    }

    if (extension == QLatin1String("png") ||
        extension == QLatin1String("bmp") ||
        extension == QLatin1String("ppm") ||
        extension == QLatin1String("xbm") ||
        extension == QLatin1String("xpm")) {
        return true;
    }

    static const QSet<QByteArray> supportedFormats = []() {
        QSet<QByteArray> formats;
        for (const auto& imageFormat : QImageWriter::supportedImageFormats()) {
            formats.insert(imageFormat);
        }
        return formats;
    }();

    if (!supportedFormats.contains(extension.toLatin1())) {
        return false;
    }

    return true;
}

QVariant SaveFileExtension::process(const QVariant& val)
{
    QString extension = val.toString();

    if (extension.startsWith(".")) {
        extension.remove(0, 1);
    }

    return QVariant::fromValue(extension);
}

QString SaveFileExtension::expected()
{
    return QStringLiteral("supported image extension");
}

// REGION

namespace {

bool isAllRegion(const QString& str)
{
    return str.compare(QLatin1String("all"), Qt::CaseInsensitive) == 0;
}

bool screenRegionIndex(const QString& str, int& index)
{
    static const QRegularExpression screenRegex(
      QStringLiteral("^screen(\\d+)$"),
      QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = screenRegex.match(str);
    if (!match.hasMatch()) {
        return false;
    }
    bool ok = false;
    index = match.captured(1).toInt(&ok);
    return ok;
}

} // namespace

bool Region::check(const QVariant& val)
{
    const QString str = val.toString().trimmed();
    // Named regions are resolved in process(), which needs a QGuiApplication.
    // At CLI parse time only a QCoreApplication exists, so validate them here
    // without querying the (not yet available) screen list.
    if (isAllRegion(str)) {
        return true;
    }
    int index = -1;
    if (screenRegionIndex(str, index)) {
        // At CLI parse time there is only a QCoreApplication, so the screen
        // list does not exist yet. Validate the index wherever it does.
        const auto* app =
          qobject_cast<const QGuiApplication*>(QCoreApplication::instance());
        return !app || (index >= 0 && index < app->screens().size());
    }
    QVariant region = process(val);
    return region.isValid();
}

QVariant Region::process(const QVariant& val)
{
    // Never create a temporary QApplication here: constructing and then
    // destroying a second application object corrupts Qt/Wayland global
    // state (see CODING_STANDARDS.md). Named regions (all/screen<N>) are
    // validated in check() without an app; numeric regions need no app at
    // all. The branches below query QGuiApplication::screens(), so without
    // a QGuiApplication there is nothing resolvable — return invalid and
    // let check()/value() reject it.
    const bool hasGuiApp = qobject_cast<const QGuiApplication*>(
                             QCoreApplication::instance()) != nullptr;
    if (!hasGuiApp) {
        const QString preStr = val.toString().trimmed();
        if (!isAllRegion(preStr)) {
            int preIndex = -1;
            if (!screenRegionIndex(preStr, preIndex)) {
                // Fall through to the numeric parse below, which needs
                // no application object.
            } else {
                return {};
            }
        } else {
            return {};
        }
    }

    QString str = val.toString().trimmed();

    // Named regions advertised on the CLI are resolved before the numeric
    // WxH+X+Y parsing, which would otherwise always reject them.
    if (isAllRegion(str)) {
        QRect desktopRect;
        const QList<QScreen*> screens = QGuiApplication::screens();
        for (QScreen* screen : screens) {
            desktopRect = desktopRect.united(screen->geometry());
        }
        return desktopRect;
    }

    int index = -1;
    if (screenRegionIndex(str, index)) {
        const QList<QScreen*> screens = QGuiApplication::screens();
        if (index >= 0 && index < screens.size()) {
            return screens.at(index)->geometry();
        }
        return {};
    }

    static const QRegularExpression regex(
      "^(-?\\d+)"     // width (any sign; rejected below if negative)
      "[x,\\.\\s]"    // separator ('x', ',', '.', or whitespace)
      "(-?\\d+)"      // height (any sign; rejected below if negative)
      "[\\+,\\.\\s]*" // separator ('+',',', '.', or whitespace)
      "(-?\\d+)"      // x (may be negative on multi-monitor desktops)
      "[\\+,\\.\\s]*" // separator ('+', ',', '.', or whitespace)
      "(-?\\d+)$"     // y (may be negative)
    );

    const QRegularExpressionMatch match = regex.match(str);
    if (!match.hasMatch()) {
        return {};
    }

    int w, h, x, y;
    bool w_ok, h_ok, x_ok, y_ok;
    w = match.captured(1).toInt(&w_ok);
    h = match.captured(2).toInt(&h_ok);
    x = match.captured(3).toInt(&x_ok);
    y = match.captured(4).toInt(&y_ok);

    if (!(w_ok && h_ok && x_ok && y_ok)) {
        return {};
    }
    // Audit F11: negative w/h were silently flipped by normalized().
    // Audit: zero w/h produced a null QRect that downstream silently
    // degraded to "no selection" (full-screen capture in screen mode)
    // instead of failing fast; CaptureLauncher already refuses < 1.
    if (w <= 0 || h <= 0) {
        return {};
    }
    // Audit: reject values that cannot describe a desktop region.
    // Unbounded magnitudes overflow QRect's x + width / y + height math
    // (signed UB) and the DPR scaling downstream. 65536 px covers any
    // real display axis (32K UHD); the origin cap keeps x + w safely
    // inside int range.
    constexpr int kMaxRegionDim = 65536;
    constexpr int kMaxRegionOrigin = 1000000;
    if (w > kMaxRegionDim || h > kMaxRegionDim || x < -kMaxRegionOrigin ||
        x > kMaxRegionOrigin || y < -kMaxRegionOrigin || y > kMaxRegionOrigin) {
        return {};
    }

    return QRect(x, y, w, h);
}
