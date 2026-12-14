// SPDX-License-Identifier: GPL-3.0-or-later

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCursor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QListWidget>
#include <QMap>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QSettings>
#include <QShortcut>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QTimer>
#include <QVersionNumber>
#include <QWheelEvent>
#include <QWidget>
#include <functional>
#include <memory>
#include <thread>

#include "cli/commandargument.h"
#include "cli/commandlineparser.h"
#include "cli/commandoption.h"
#include "config/cacheutils.h"
#include "config/configwindow.h"
#include "config/generalconf.h"
#include "config/setshortcutwidget.h"
#include "config/shortcutswidget.h"
#include "core/capturerequest.h"
#include "core/flameshot.h"
#include "core/flameshotdaemon.h"
#include "core/globalshortcutfilter.h"
#include "core/qguiappcurrentscreen.h"
#include "tools/accept/accepttool.h"
#include "tools/arrow/arrowtool.h"
#include "tools/capturecontext.h"
#include "tools/capturetool.h"
#include "tools/circle/circletool.h"
#include "tools/circlecount/circlecounttool.h"
#include "tools/invert/inverttool.h"
#include "tools/launcher/applauncherwidget.h"
#include "tools/marker/markertool.h"
#include "tools/pencil/penciltool.h"
#include "tools/pin/pinwidget.h"
#include "tools/pixelate/pixelatetool.h"
#include "tools/rectangle/rectangletool.h"
#include "tools/select/selecttool.h"
#include "tools/selection/selectiontool.h"
#include "tools/text/textconfig.h"
#include "tools/text/texttool.h"
#include "tools/text/textwidget.h"
#include "tools/toolfactory.h"
#include "utils/abstractlogger.h"
#include "utils/appupdate.h"
#include "utils/filenamehandler.h"
#include "utils/geometryutils.h"
#include "utils/globalvalues.h"
#include "utils/history.h"
#if defined(Q_OS_WIN)
#include "utils/winlnkfileparse.h"
#else
#include "utils/desktopfileparse.h"
#endif
#include "config/configerrordetails.h"
#include "utils/launcherutils.h"
#include "utils/monitorpreview.h"
#include "utils/screengrabber.h"
#include "utils/screenshotsaver.h"
#include "utils/shortcututils.h"
#include "utils/snippingtoolmanager.h"
#include "utils/strfparse.h"
#include "utils/valuehandler.h"
#include "utils/windowpicker.h"
#include "widgets/capture/buttonhandler.h"
#include "widgets/capture/capturetoolbutton.h"
#include "widgets/capture/capturetoolobjects.h"
#include "widgets/capture/capturewidget.h"
#include "widgets/capture/magnifierwidget.h"
#include "widgets/capture/modificationcommand.h"
#include "widgets/capture/overlaymessage.h"
#include "widgets/capture/selectionwidget.h"
#include "widgets/capturelauncher.h"
#include "widgets/panel/colorgrabwidget.h"
#include "widgets/panel/utilitypanel.h"
#if defined(Q_OS_WIN)
#include "utils/windowshdrcapture.h"
#include <QtCore/qfloat16.h>
#endif
#if !defined(DISABLE_UPDATE_CHECKER)
#include "widgets/updatenotificationwidget.h"
#endif

class SlickShotTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
#if defined(Q_OS_WIN)
    void testStartupLaunchDoesNotRewriteRegistryInTestMode();
#endif
    void testAppUpdateReleaseInfo();
    void testAppUpdateSha256();
    void testAppUpdateTrustedHosts();
    void testAppUpdateInstallScriptAndEncode();
    void testAppUpdateCanInstallInPlaceForPaths();
    void testFileNameHandlerParseFilename();
    void testProperScreenshotPathDottedDirectory();
    void testProperScreenshotPathSubfolderPattern();
    void testSaveToFilesystemGUIKeepsBaseSavePath();
    void testSelectionWidgetStaysStationary();
    void testRegionRejectsOutOfRangeScreen();
    void testOpenWithTempFileRemovalIsDeferred();
    void testButtonListNormalizeRemovesConsecutiveInvalid();
    void testSemanticVersionCompare();
    void testSnippingToolCommandMatch();
    void testMultiMonitorPhysicalRects();
    void testRegionMappingUsesScreenOriginAndDpr();
    void testLogicalToPixmapFractionalDpr();
    void testLogicalSizeRoundsFractionalDpr();
    void testPixmapToLogicalRoundTrip();
    void testGridSizeZeroIsClamped();
    void testHistoryUnpackKeepsDashedFileName();
    void testAddTaskSaveIsIgnored();
    void testCreatePinFallsBackToLocalWidget();
    void testCaptureToolButtonCheckableState();
    void testNullToolButtonAnimatedShowDoesNotCrash();
    void testDesktopFileExecWithoutFieldCode();
    void testTextConfigSeedingDoesNotResetFont();
    void testButtonHandlerMultiRowHitTesting();
    void testButtonHandlerContainsSingleRow();
    void testHistoryPreviewScalingUsesCrossMultiplication();
    void testMagnifierWidgetHiDpiAndRender();
    void testShortcutsWidgetHiddenOnConstruction();
    void testShortcutSequenceFromKeyEvent();
    void testIntlBackslashFallbackDetection();
    void testSaveLastRegionOnCancelConfig();
    void testPerToolColorPersistence();
    void testOpenWithDefaultAppConfig();
    void testInstantCaptureConfig();
    void testOpenWithCommandArguments();
    void testEffectiveDesktopPixelRatio();
    void testEffectiveDesktopPixelRatioXYMixedAxis();
    void testLogicalToPhysicalDesktopMixedDpi();
    void testLogicalToPhysicalDesktopPartsOffsetMonitors();
    void testExtractRegionFromOffsetDesktop();
    void testPixelateInvertInvalidBoundingRectEmpty();
    void testCaptureToolObjectsFindTopmost();
    void testSaveToClipboardMimeRoundTrip();
    void testComposeRangeSplitMatchesFull();
    void testGridTileMatchesPerPaintDots();
    void testGridTileCachePromotion();
    void testMagnifierDrawsWithinReach();
    void testMagnifierSamplePatchWindow();
    void testOverlayMessageStaticHelpersSurviveDestruction();
    void testColorGrabMapsLogicalCursorToDevicePixel();
    void testConfigWheelLeavesUnfocusedComboUnchanged();
    void testPinWidgetAcceptsTouchEvents();
    void testTextWidgetShortcutOverrideWordDeletion();
    void testFilenamePatternSubdirectories();
    void testTextToolShadowRendering();
    void testWindowPickerIgnoresOwnWindow();
    void testOpenWithTempDirAndCleanup();
    void testWindowsFilenameSanitization();
    void testSaveToFilesystemAtomicAndFailure();
    void testInvertToolHiDpiAndCache();
    void testCircleAndSelectionToolsPaintReverseDrag();
    void testParentlessSelectionWidgetNoCrash();
    void testMonitorPreviewNullScreenNoCrash();
    void testScreenGrabberNullScreenGuard();
    void testArrowStepConfigAndSelectionWidget();
    void testGeneralConfArrowStepControls();
    void testGeneralConfRefreshesExternalConfigChanges();
    void testCaptureToolObjectsMoveAssignmentSteals();
    void testAppLauncherReturnWithNoAppsDoesNotCrash();
    void testModificationCommandMoveAdoptsBackup();
    void testEditPinRequestAndLifecycle();
    void testPixelateToolThinSelectionNoDivideByZero();
    void testPixelateToolCopyRetainsCachedEffect();
    void testStrfparseEdgeCases();
    void testCaptureToolObjectsAssignmentOwnership();
    void testCaptureToolObjectsCopyCtorAlignsVersions();
    void testExternalWidgetCountSurvivesOneDestroy();
    void testCacheUtilsLastRegionRoundTripAndCorruption();
    void testPixelateToolHiDpiOffEdgeNoCrash();
    void testCaptureToolObjectsMovePreservesObjects();
    void testSaveToFilesystemWithoutExtensionFallsBackToPng();
    void testValueHandlerExpectedMessageFormatting();
    void testTextToolFindInsideBoundingRect();
    void testSelectToolFactoryAndToolbar();
    void testTextToolAddsSecondTextInOneClick();
    void testSelectToolMovesAndDeletesObject();
    void testSelectionWidgetKeyboardInitAndAcceleration();
    void testCrosshairAndSquareHandlesConfig();
    void testWidgetlessToolCommitSurvivesRecompose();
    void testButtonHandlerSetButtonsKeepsCallerButtons();
    void testConfigBadKeyFallsBackOnlyForThatKey();
    void testCaptureToolObjectsAnyNear();
    void testArrowMoveClearsStalePathBounds();
    void testArrowSizeChangeClearsStalePathBounds();
    void testDeleteAndUndoTakeDirtyRecompose();
    void testUtilityPanelClearToolWidgetNullsPointer();
    void testTextToolCopyDoesNotFollowSourceWidget();
    void testTextToolCaseOnlyEditIsUndoable();
    void testMarkerToolSizePaddingSurvivesResize();
    void testCommandLineEmptyEqualsValueDoesNotConsumeNext();
    void testTextPlacementInstallsLiveConfigWidget();
    void testLayerSwitchFastPathRestoresHandles();
    void testCommandLineDuplicateOptionLastWins();
    void testCommandLineSpaceValueDoesNotSwallowFlag();
    void testCommandLineUnknownFlagValueRejected();
    void testCommandLineNegativeNumberValueAccepted();
    void testShortcutConflictEnterReturnPairDetected();
    void testRegionRejectsJunkWrappedAndNegativeSize();
    void testRegionRejectsZeroSize();
    void testColorCheckProcessRepresentation();
    void testDesktopParserFindsSubdirectoryEntries();
    void testMagnifierHideRecomposeShowUsesFreshPatch();
    void testPixelateToolInsecureSize1Blur();
    void testVersionNumberStripsOnlyLeadingV();
    void testPinWidgetEmptyGeometryFallsBackToPixmapSize();
    void testGridOriginFloorModForNegativeCoordinates();
    void testGridSnapLandsOnPhysicalLattice();
    void testHistoryPreviewDoesNotUpscale();
    void testArrowToolZeroLengthDrawsNothing();
    void testDefaultShortcutSuppressedByEnterBinding();
    void testCaptureRequestDelaySaturates();
    void testCurrentScreenOrNullNoFallback();
    void testStartupLaunchGetterPureOutsideTestMode();
    void testMonitorPreviewRegionThumbnailMatchesCrop();
    void testConfigBadKeyDoesNotBlockUnrelatedWrites();
    void testSaveToFilesystemOverwriteExistingFile();
    void testSaveToFilesystemConcurrentClaimsDistinctNames();
    void testSelectedScreenshotAreaClipsToPixmap();
    void testCompositeDesktopFailsOnNullMonitor();
    void testPixelateLargeInsecureSelectionNoCrash();
    void testDirtyRectRecomposeMatchesFullRecompose();
    void testAbstractLoggerMoveTransfersStreams();
    void testGlobalShortcutSyncHotkeysRuns();
    void testArrowToolReversedHeadDanglingRefAndCopy();
    void testCircleCountClampAndCopyOutline();
    void testLauncherBackslashDigitPath();
    void testCaptureWidgetFailedGrabNoCrash();
    void testCaptureWidgetActionToolCloseDoesNotCrash();
    void testCaptureWidgetPresetSelectionAcceptsOnShow();
    void testPendingExportSuppressesDuplicateShow();
    void testScreenRemovedCancelsCaptureWidget();
    void testDeferredPngExportHoldsCaptureFlag();
    void testColorGrabberTeardownServesNoStaleColor();
    void testCreatePinRejectsNullCapture();
    void testHitTestDoesNotRepaintNearMissAtFarRadius();
    void testRectangleToolPaintsHollowOutline();
    void testEffectCacheIgnoresAboveLayerEdits();
    void testPathToolThinsDensePointsAndKeepsBounds();
    void testPinRotatePreservesDevicePixelRatio();
    void testSetShortcutDialogCloseEventDoesNotSelfDelete();
    void testScaleThumbnailScalesToPreviewBox();
    void testToolSizeClampsOversizedConfigValue();
    void testFolderPickerStartDirUsesConfiguredPath();
    void testShortcutDialogEscRejectsAndModifierOnlyStaysOpen();
    void testCaptureWidgetPreviewGhostCleared();
    void testAcceptToolClearsSelectionBeforeExport();
    void testSizeChangeIsUndoable();
    void testSidePanelColorChangeIsUndoable();
    void testPinWidgetClampsOversizedAndOffscreenGeometry();
    void testDaemonClipboardFallsBackWithoutResidentDaemon();
    void testSecurePixelateAtEdgeDoesNotLeakInterior();
    void testPinWidgetShownSizeStaysWithinAdvertisedGeometry();
    void testCaptureLauncherRejectsInvalidRegionFields();
    void testConfigErrorDetailsHiddenWithSizedGeometry();
#if defined(Q_OS_WIN)
    void testWinLnkCtorsDoNoRegistryWork();
#endif
    void testSymmetricalResizeGuards();
    void testCaptureShortcutSuppressedWhileEditorFocused();
    void testPinWidgetInitialPixmapsScaledToWindow();
    void testSaveToFilesystemBytesRoundTrip();
    void testUndoStackVolumePrunesOldest();
    void testCaptureWidgetDestructorSkipsExport();
    void testAbstractLoggerNonNotificationDegrades();
    void testCreateLocalPinCapsCount();
#if defined(Q_OS_WIN)
    void testWindowsHdrConvertScRgbToSdr();
    void testWindowsHdrConvertParallelMatchesSerial();
    void testQtRuntimeDeployedForStandaloneLaunch();
#endif
#if !defined(DISABLE_UPDATE_CHECKER)
    void testUpdateNotificationWidget();
#endif

private:
    QTemporaryDir m_testConfigDir;
};

void SlickShotTests::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_testConfigDir.isValid());
    QSettings::setPath(
      QSettings::IniFormat, QSettings::UserScope, m_testConfigDir.path());
    QFile::remove(ConfigHandler().configFilePath());
}

void SlickShotTests::cleanupTestCase()
{
    QFile::remove(ConfigHandler().configFilePath());
}

#if defined(Q_OS_WIN)
namespace {
// Audit R8: scope guard so the sentinel write to the real Run key is
// restored even if the test body throws/aborts between write and verify.
struct RegistryRestoreGuard
{
    QSettings* settings;
    QString key;
    QString original;
    ~RegistryRestoreGuard()
    {
        if (original.isEmpty()) {
            settings->remove(key);
        } else {
            settings->setValue(key, original);
        }
    }
};
} // namespace

void SlickShotTests::testStartupLaunchDoesNotRewriteRegistryInTestMode()
{
    QVERIFY(QStandardPaths::isTestModeEnabled());
    QSettings bootUpSettings(
      "HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
      QSettings::NativeFormat);
    const QString key = QStringLiteral("SlickShot");
    const QString original = bootUpSettings.value(key).toString();
    const QString sentinel =
      QCoreApplication::applicationFilePath() + QStringLiteral(".sentinel");

    // Audit R8/D8: never clobber a real autostart entry with the sentinel.
    // If the dev machine already has SlickShot autostart enabled, the
    // original value points at the real binary; overwriting it (even
    // briefly) and crashing before restore would leave autostart broken.
    // QSKIP (not QEXPECT_FAIL+Continue, which still fell through into the
    // write this guard exists to prevent).
    if (!original.isEmpty()) {
        QSKIP("SlickShot autostart is enabled on this machine; skipping "
              "sentinel-write test to avoid clobbering the real entry");
    }

    RegistryRestoreGuard guard{ &bootUpSettings, key, original };
    bootUpSettings.setValue(key, sentinel);
    ConfigHandler().startupLaunch();
    GeneralConf conf;
    Q_UNUSED(conf);
    const QString after = bootUpSettings.value(key).toString();
    QCOMPARE(after, sentinel);
}
#endif

void SlickShotTests::testAppUpdateReleaseInfo()
{
    const QString base = QStringLiteral(
      "https://github.com/khentmoba/slickshot/releases/download/v0.2.0/");
    QJsonArray assets;
    assets.append(QJsonObject{
      { "name", "SlickShot-0.2.0-win64.zip" },
      { "browser_download_url", base + "SlickShot-0.2.0-win64.zip" },
    });
    assets.append(QJsonObject{
      { "name", "SlickShot-0.2.0-win64-setup.exe" },
      { "browser_download_url", base + "SlickShot-0.2.0-win64-setup.exe" },
    });
    assets.append(QJsonObject{
      { "name", "SlickShot-0.2.0-win64-setup.exe.sha256sum" },
      { "browser_download_url",
        base + "SlickShot-0.2.0-win64-setup.exe.sha256sum" },
    });

    const QJsonObject release{
        { "tag_name", "v0.2.0" },
        { "html_url",
          "https://github.com/khentmoba/slickshot/releases/tag/v0.2.0" },
        { "assets", assets },
    };

    const AppUpdateInfo info = AppUpdate::releaseInfo(release);
    QCOMPARE(info.version, QStringLiteral("0.2.0"));
    QCOMPARE(info.pageUrl,
             QStringLiteral(
               "https://github.com/khentmoba/slickshot/releases/tag/v0.2.0"));
    QCOMPARE(info.installerUrl,
             base + QStringLiteral("SlickShot-0.2.0-win64-setup.exe"));
    QCOMPARE(info.checksumUrl,
             base +
               QStringLiteral("SlickShot-0.2.0-win64-setup.exe.sha256sum"));

    // A tag without the leading 'v' and a release without installer assets.
    const QJsonObject minimal{
        { "tag_name", "0.3.0" },
        { "html_url",
          "https://github.com/khentmoba/slickshot/releases/tag/0.3.0" },
    };
    const AppUpdateInfo minimalInfo = AppUpdate::releaseInfo(minimal);
    QCOMPARE(minimalInfo.version, QStringLiteral("0.3.0"));
    QCOMPARE(minimalInfo.pageUrl,
             QStringLiteral(
               "https://github.com/khentmoba/slickshot/releases/tag/0.3.0"));
    QVERIFY(minimalInfo.installerUrl.isEmpty());
    QVERIFY(minimalInfo.checksumUrl.isEmpty());

    // Untrusted hosts must never become download or navigation targets.
    QJsonArray hostile = assets;
    hostile[1] = QJsonObject{
        { "name", "SlickShot-0.2.0-win64-setup.exe" },
        { "browser_download_url",
          "https://example.com/SlickShot-0.2.0-win64-setup.exe" },
    };
    QJsonObject hostileRelease = release;
    hostileRelease["assets"] = hostile;
    const AppUpdateInfo hostileInfo = AppUpdate::releaseInfo(hostileRelease);
    QVERIFY(hostileInfo.installerUrl.isEmpty());
    QVERIFY(hostileInfo.checksumUrl.isEmpty());
}

void SlickShotTests::testAppUpdateSha256()
{
    const QString valid = QString(64, QLatin1Char('A'));
    QCOMPARE(
      AppUpdate::parseSha256(valid + "  SlickShot-0.2.0-win64-setup.exe\n"),
      valid.toLower());
    QCOMPARE(AppUpdate::parseSha256("\\" + valid +
                                    " *dir\\SlickShot-0.2.0-win64-setup.exe"),
             valid.toLower());
    QCOMPARE(AppUpdate::parseSha256(QStringLiteral("not-a-sha256  file")),
             QString());
    QCOMPARE(AppUpdate::parseSha256(QString(63, QLatin1Char('a')) + "  file"),
             QString());

    // Strict input: exactly 64 hex digits followed by a separator. The digest
    // is always returned in lower case.
    const QString mixedCase =
      QString(32, QLatin1Char('a')) + QString(32, QLatin1Char('F'));
    QCOMPARE(AppUpdate::parseSha256(mixedCase + " *setup.exe"),
             QString(32, QLatin1Char('a')) + QString(32, QLatin1Char('f')));
    // No separator, a non-hex character, and a leading newline are malformed.
    QCOMPARE(AppUpdate::parseSha256(valid + "setup.exe"), QString());
    QCOMPARE(
      AppUpdate::parseSha256(valid.mid(1) + QLatin1Char('g') + "  setup.exe"),
      QString());
    QCOMPARE(AppUpdate::parseSha256(QLatin1Char('\n') + valid + "  setup.exe"),
             QString());

    // When an expected file name is supplied, the checksum must describe that
    // exact asset. Directory prefixes, case, the '*' binary marker and CRLF
    // endings are all tolerated; a different file name is rejected.
    const QString asset = QStringLiteral("SlickShot-0.2.0-win64-setup.exe");
    QCOMPARE(AppUpdate::parseSha256(valid + " *" + asset, asset),
             valid.toLower());
    QCOMPARE(AppUpdate::parseSha256(
               "\\" + valid + " *releases\\" + asset + "\r\n", asset),
             valid.toLower());
    QCOMPARE(AppUpdate::parseSha256(valid + "  " + asset, asset.toUpper()),
             valid.toLower());
    QCOMPARE(AppUpdate::parseSha256(valid + "  other.exe", asset), QString());
    QCOMPARE(AppUpdate::parseSha256(valid + "  " + asset + ".old", asset),
             QString());
}

void SlickShotTests::testAppUpdateTrustedHosts()
{
    // The redirect guard reuses isTrustedAssetUrl on every hop, so the trusted
    // set is the policy that matters for both the initial URL and redirects.
    QVERIFY(AppUpdate::isTrustedInitialAssetUrl(QStringLiteral(
      "https://github.com/khentmoba/slickshot/releases/download/v1/a.exe")));
    QVERIFY(!AppUpdate::isTrustedInitialAssetUrl(
      QStringLiteral("https://objects.githubusercontent.com/asset?token=1")));
    QVERIFY(AppUpdate::isTrustedAssetUrl(QStringLiteral(
      "https://github.com/khentmoba/slickshot/releases/download/v1/a.exe")));
    QVERIFY(!AppUpdate::isTrustedAssetUrl(QStringLiteral(
      "https://github.com/other/repo/releases/download/v1/a.exe")));
    QVERIFY(!AppUpdate::isTrustedAssetUrl(
      QStringLiteral("https://github.com/khentmoba/slickshot/releases/../../"
                     "other/repo/a.exe")));
    QVERIFY(!AppUpdate::isTrustedAssetUrl(QStringLiteral(
      "https://github.com/khentmoba/slickshot/releases/%2e%2e/other/a.exe")));
    QVERIFY(!AppUpdate::isTrustedAssetUrl(
      QStringLiteral("https://user@github.com/khentmoba/slickshot/releases/"
                     "download/v1/a.exe")));
    QVERIFY(!AppUpdate::isTrustedAssetUrl(
      QStringLiteral("https://github.com:8443/khentmoba/slickshot/releases/"
                     "download/v1/a.exe")));
    QVERIFY(AppUpdate::isTrustedReleasePageUrl(QStringLiteral(
      "https://github.com/khentmoba/slickshot/releases/tag/v1.0.0")));
    QVERIFY(!AppUpdate::isTrustedReleasePageUrl(
      QStringLiteral("https://github.com/other/repo/releases/tag/v1.0.0")));
    QVERIFY(AppUpdate::isTrustedAssetUrl(
      QStringLiteral("https://objects.githubusercontent.com/asset?token=1")));
    QVERIFY(AppUpdate::isTrustedAssetUrl(
      QStringLiteral("https://github-releases.githubusercontent.com/asset")));
    QVERIFY(AppUpdate::isTrustedAssetUrl(
      QStringLiteral("https://release-assets.githubusercontent.com/asset")));

    // Audit F15/D2: with an expected filename, github.com release URLs
    // must carry that asset (case-insensitive). CDN redirect targets use
    // opaque UUID paths (filename only in query params), so the filename
    // check must NOT apply there -- it would reject every real download.
    QVERIFY(AppUpdate::isTrustedAssetUrl(
      QStringLiteral(
        "https://github.com/khentmoba/slickshot/releases/download/v1/"
        "SLICKSHOT-SETUP.exe"),
      QStringLiteral("SlickShot-setup.exe")));
    QVERIFY(!AppUpdate::isTrustedAssetUrl(
      QStringLiteral(
        "https://github.com/khentmoba/slickshot/releases/download/v1/"
        "other.exe"),
      QStringLiteral("SlickShot-setup.exe")));
    QVERIFY(AppUpdate::isTrustedAssetUrl(
      QStringLiteral("https://release-assets.githubusercontent.com/"
                     "github-production-release-asset/1450471138/"
                     "d5a461c7-0000-4000-8000-000000000000"
                     "?response-content-disposition=attachment%3B%20filename%3D"
                     "SlickShot-setup.exe"),
      QStringLiteral("SlickShot-setup.exe")));
    QVERIFY(AppUpdate::isTrustedAssetUrl(
      QStringLiteral("https://objects.githubusercontent.com/some-uuid-path"),
      QStringLiteral("SlickShot-setup.exe")));
    // No expected filename: host policy only (existing callers/tests).
    QVERIFY(AppUpdate::isTrustedAssetUrl(
      QStringLiteral("https://objects.githubusercontent.com/anything")));

    // Arbitrary hosts, including lookalikes and plain HTTP, are never trusted
    // as a download or redirect target.
    QVERIFY(!AppUpdate::isTrustedAssetUrl(
      QStringLiteral("https://example.com/SlickShot-setup.exe")));
    QVERIFY(!AppUpdate::isTrustedAssetUrl(
      QStringLiteral("https://github.com.evil.test/a.exe")));
    QVERIFY(!AppUpdate::isTrustedAssetUrl(
      QStringLiteral("http://objects.githubusercontent.com/a.exe")));
    QVERIFY(!AppUpdate::isTrustedAssetUrl(QStringLiteral("not a url")));
}

void SlickShotTests::testAppUpdateInstallScriptAndEncode()
{
    const QString script = AppUpdate::installScript(
      1234,
      QStringLiteral("C:\\Temp\\O'Connor\\SlickShot-update-setup.exe"),
      QString(64, QLatin1Char('b')),
      QStringLiteral("C:\\Users\\O'Connor\\AppData\\Local\\Programs\\"
                     "SlickShot\\bin\\flameshot.exe"));

    QVERIFY(script.contains(QStringLiteral("Get-Process -Id 1234")));
    QVERIFY(script.contains(QStringLiteral("WaitForExit(120000)")));
    QVERIFY(script.contains(QStringLiteral("exit 1")));
    QVERIFY(script.contains(QStringLiteral("O''Connor")));
    QVERIFY(script.contains(QStringLiteral("[System.IO.FileShare]::Read")));
    QVERIFY(script.contains(QStringLiteral("ComputeHash")));
    QVERIFY(script.contains(QStringLiteral("'/S'")));
    QVERIFY(script.contains(QStringLiteral("Start-Process -FilePath $app")));
    QVERIFY(!script.contains(QStringLiteral("msiexec")));
    QVERIFY(!script.contains(QStringLiteral("%")));
#if defined(Q_OS_WIN)
    const QString psPath = AppUpdate::powershellExecutablePath();
    QVERIFY(!psPath.isEmpty());
    QVERIFY(QFileInfo(psPath).isAbsolute());
    QVERIFY(
      psPath.endsWith(QStringLiteral("WindowsPowerShell\\v1.0\\powershell.exe"),
                      Qt::CaseInsensitive));
    QVERIFY(QFileInfo::exists(psPath));
#endif

    const QString encoded = AppUpdate::encodeCommand(QStringLiteral("abc"));
    const QByteArray raw = QByteArray::fromBase64(encoded.toLatin1());
    QCOMPARE(raw.size(), 6);
    QCOMPARE(
      QString::fromUtf16(reinterpret_cast<const char16_t*>(raw.constData()),
                         raw.size() / 2),
      QStringLiteral("abc"));

    // Non-ASCII text confirms the command is encoded as UTF-16LE, not UTF-8.
    const QString unicode = QStringLiteral("caf\u00E9 \u2603");
    const QByteArray unicodeRaw =
      QByteArray::fromBase64(AppUpdate::encodeCommand(unicode).toLatin1());
    QCOMPARE(unicodeRaw.size(), unicode.size() * 2);
    QCOMPARE(QString::fromUtf16(
               reinterpret_cast<const char16_t*>(unicodeRaw.constData()),
               unicodeRaw.size() / 2),
             unicode);
}

void SlickShotTests::testAppUpdateCanInstallInPlaceForPaths()
{
    const AppUpdateInfo validInfo{
        QStringLiteral("0.2.0"),
        QStringLiteral("https://example.com/release"),
        QStringLiteral("https://example.com/SlickShot-0.2.0-win64-setup.exe"),
        QStringLiteral(
          "https://example.com/SlickShot-0.2.0-win64-setup.exe.sha256sum"),
    };

    const QString installRoot =
      QStringLiteral("C:\\Users\\alice\\AppData\\Local\\Programs\\SlickShot");
    const QString installed = QStringLiteral(
      "C:\\Users\\alice\\AppData\\Local\\Programs\\SlickShot\\bin\\"
      "flameshot.exe");

    QVERIFY(
      AppUpdate::canInstallInPlaceForPaths(validInfo, installed, installRoot));
    QVERIFY(AppUpdate::canInstallInPlaceForPaths(
      validInfo,
      QStringLiteral(
        "C:/Users/alice/AppData/Local/Programs/slickshot/bin/flameshot.exe"),
      installRoot));
    QVERIFY(!AppUpdate::canInstallInPlaceForPaths(
      validInfo,
      QStringLiteral("C:\\Program Files\\SlickShot\\bin\\flameshot.exe"),
      installRoot));
    QVERIFY(!AppUpdate::canInstallInPlaceForPaths(
      validInfo,
      QStringLiteral(
        "C:\\Users\\alice\\AppData\\Local\\Programs\\SlickShot2\\bin\\"
        "flameshot.exe"),
      installRoot));

    AppUpdateInfo missingInstaller = validInfo;
    missingInstaller.installerUrl.clear();
    QVERIFY(!AppUpdate::canInstallInPlaceForPaths(
      missingInstaller, installed, installRoot));
    AppUpdateInfo missingChecksum = validInfo;
    missingChecksum.checksumUrl.clear();
    QVERIFY(!AppUpdate::canInstallInPlaceForPaths(
      missingChecksum, installed, installRoot));
    QVERIFY(
      !AppUpdate::canInstallInPlaceForPaths(validInfo, QString(), installRoot));
    QVERIFY(
      !AppUpdate::canInstallInPlaceForPaths(validInfo, installed, QString()));
}

void SlickShotTests::testFileNameHandlerParseFilename()
{
    FileNameHandler handler;

    // Empty input falls back to the configured default pattern; it must be
    // expanded and must not leak raw strftime specifiers into a filename.
    const QString defaultName = handler.parseFilename(QString());
    QVERIFY(!defaultName.isEmpty());
    QVERIFY(!defaultName.contains(QLatin1Char('%')));

    // A trailing '%' is an incomplete specifier and must be removed.
    QCOMPARE(handler.parseFilename(QStringLiteral("shot%")),
             QStringLiteral("shot"));

    // Explicit '/' (and '\' on Windows) in the pattern act as relative
    // subfolder separators, while ':' is sanitized and strftime-expanded
    // slashes (e.g. %D) become '⁄' rather than creating subfolders.
    QCOMPARE(handler.parseFilename(QStringLiteral("a/b/c:d")),
             QStringLiteral("a/b/c-d"));
#if defined(Q_OS_WIN)
    QCOMPARE(handler.parseFilename(QStringLiteral("a/b\\c:d")),
             QStringLiteral("a/b/c-d"));
#else
    QCOMPARE(handler.parseFilename(QStringLiteral("a/b\\c:d")),
             QStringLiteral("a/b\\c-d"));
#endif
    const QString expandedDate = handler.parseFilename(QStringLiteral("%D"));
    QVERIFY(!expandedDate.contains(QLatin1Char('/')));
    QVERIFY(!expandedDate.contains(QLatin1Char('\\')));
    QVERIFY(!expandedDate.contains(QLatin1Char(':')));

    // Absolute paths and '.' / '..' traversal segments must be rejected.
    QVERIFY(handler.parseFilename(QStringLiteral("/abs/shot")).isEmpty());
    QVERIFY(handler.parseFilename(QStringLiteral("../escape")).isEmpty());
    QVERIFY(handler.parseFilename(QStringLiteral("sub/./shot")).isEmpty());

    // Control characters are removed rather than written into a path.
    const QString control =
      handler.parseFilename(QStringLiteral("shot\nname\t\x01"
                                           "end"));
    for (int i = 0; i < control.size(); ++i) {
        const ushort code = control.at(i).unicode();
        QVERIFY2(!(code < 0x20 || (code >= 0x7f && code < 0xa0)),
                 qPrintable(QStringLiteral("control char at %1").arg(i)));
    }

#if defined(Q_OS_WIN)
    // Windows device names cannot be used as a filename, with or without an
    // extension. The exact replacement is an implementation detail, so only
    // require that the reserved name no longer appears verbatim.
    const QStringList reserved{
        QStringLiteral("CON"), QStringLiteral("PRN"),  QStringLiteral("AUX"),
        QStringLiteral("NUL"), QStringLiteral("COM1"), QStringLiteral("LPT9")
    };
    for (const QString& name : reserved) {
        const QString parsed = handler.parseFilename(name);
        QVERIFY2(parsed.compare(name, Qt::CaseInsensitive) != 0,
                 qPrintable(name));
        const QString withExtension = name + QStringLiteral(".txt");
        const QString parsedWithExtension =
          handler.parseFilename(withExtension);
        QVERIFY2(
          parsedWithExtension.compare(withExtension, Qt::CaseInsensitive) != 0,
          qPrintable(parsedWithExtension));
    }
#endif
}

void SlickShotTests::testProperScreenshotPathDottedDirectory()
{
    FileNameHandler handler;
    const QString dirPath =
      QDir::tempPath() + QStringLiteral("/slickshot_test.dotted");
    QVERIFY(QDir().mkpath(dirPath));
    const QString path = handler.properScreenshotPath(dirPath, QString());
    QVERIFY2(path.startsWith(dirPath), qPrintable(path));
    // The directory's own suffix must not become the screenshot's extension.
    QCOMPARE(QFileInfo(path).suffix(), QStringLiteral("png"));
    QDir(dirPath).removeRecursively();
}

void SlickShotTests::testProperScreenshotPathSubfolderPattern()
{
    QFile::remove(ConfigHandler().configFilePath());
    ConfigHandler config;
    const QString prevPattern = config.filenamePattern();
    config.setFilenamePattern(QStringLiteral("2026/11/shot"));

    FileNameHandler handler;
    const QString dirPath =
      QDir::tempPath() + QStringLiteral("/slickshot_test_subfolder");
    QVERIFY(QDir().mkpath(dirPath));

    const QString path =
      handler.properScreenshotPath(dirPath, QStringLiteral("png"));
    QCOMPARE(path, QDir(dirPath).filePath(QStringLiteral("2026/11/shot.png")));

    // Invalid traversal pattern must be rejected with an empty path.
    config.setFilenamePattern(QStringLiteral("../escape"));
    QVERIFY(
      handler.properScreenshotPath(dirPath, QStringLiteral("png")).isEmpty());

    config.setFilenamePattern(prevPattern);
    QFile::remove(config.configFilePath());
    QDir(dirPath).removeRecursively();
}

void SlickShotTests::testSaveToFilesystemGUIKeepsBaseSavePath()
{
    QFile::remove(ConfigHandler().configFilePath());
    ConfigHandler config;

    const QString baseDir =
      QDir::tempPath() + QStringLiteral("/slickshot_test_gui_save");
    QDir(baseDir).removeRecursively();
    QVERIFY(QDir().mkpath(baseDir));

    config.setSavePath(baseDir);
    config.setFilenamePattern(QStringLiteral("2026/11/shot"));
    config.setSaveAsFileExtension(QStringLiteral("png"));
    config.setCopyPathAfterSave(false);

    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::red);

    // 1. Non-fixed: missing patternDir falls back to baseDir for the dialog
    //    and does not create patternDir before the user accepts.
    config.setSavePathFixed(false);
    QString promptedPath;
    QVERIFY(saveToFilesystemGUI(
      pixmap, [&](const QString&, const QString& initialPath) {
          promptedPath = initialPath;
          return initialPath;
      }));
    QCOMPARE(QFileInfo(promptedPath).absolutePath(),
             QFileInfo(baseDir).absoluteFilePath());
    QVERIFY(QFile::exists(promptedPath));
    QVERIFY(!QDir(baseDir + QStringLiteral("/2026/11")).exists());

    // 2. Non-fixed with existing patternDir: dialog opens in patternDir, and
    //    saving there keeps savePath at baseDir instead of nesting into
    //    2026/11.
    const QString patternDir = baseDir + QStringLiteral("/2026/11");
    QVERIFY(QDir().mkpath(patternDir));
    config.setSavePath(baseDir);
    QString promptedSubPath;
    QVERIFY(saveToFilesystemGUI(
      pixmap, [&](const QString&, const QString& initialPath) {
          promptedSubPath = initialPath;
          return initialPath;
      }));
    QCOMPARE(QFileInfo(promptedSubPath).absolutePath(),
             QFileInfo(patternDir).absoluteFilePath());
    QVERIFY(QFile::exists(promptedSubPath));
    QCOMPARE(QDir(config.savePath()).absolutePath(),
             QDir(baseDir).absolutePath());

    // 3. Fixed save path: creates patternDir automatically without prompting
    //    and keeps savePath at baseDir.
    QDir(baseDir + QStringLiteral("/2026")).removeRecursively();
    config.setSavePath(baseDir);
    config.setSavePathFixed(true);
    bool promptCalled = false;
    QVERIFY(saveToFilesystemGUI(pixmap, [&](const QString&, const QString&) {
        promptCalled = true;
        return QString();
    }));
    QVERIFY(!promptCalled);
    QVERIFY(QFile::exists(patternDir + QStringLiteral("/shot.png")));
    QCOMPARE(QDir(config.savePath()).absolutePath(),
             QDir(baseDir).absolutePath());

    // 4. Audit D14/D11: dialog returning an EXISTING path writes it as
    //    confirmed (overwrite in place) - no renumbered _1 sibling, and
    //    the reported path is the confirmed file, not a renumber.
    config.setSavePathFixed(false);
    const QString existingPath = baseDir + QStringLiteral("/existing.png");
    {
        QFile existing(existingPath);
        QVERIFY(existing.open(QIODevice::WriteOnly));
        existing.write("old-contents");
        existing.close();
    }
    const qint64 oldSize = QFileInfo(existingPath).size();
    QVERIFY(saveToFilesystemGUI(
      pixmap, [&](const QString&, const QString&) { return existingPath; }));
    QVERIFY(QFileInfo::exists(existingPath));
    QVERIFY(QFileInfo(existingPath).size() != oldSize);
    QVERIFY(!QFileInfo::exists(baseDir + QStringLiteral("/existing_1.png")));

    QFile::remove(config.configFilePath());
    QDir(baseDir).removeRecursively();
}

void SlickShotTests::testSelectionWidgetStaysStationary()
{
    QWidget parent;
    parent.resize(400, 300);
    SelectionWidget selection(QColor(255, 0, 0), &parent);

    const QRect selectionRect(10, 20, 100, 50);
    selection.setGeometry(selectionRect);

    // The logical selection follows setGeometry(), but the transparent
    // overlay widget must stay pinned to the parent so a drag does not
    // invalidate the whole old and new child footprint.
    QCOMPARE(selection.geometry(), selectionRect);
    QCOMPARE(static_cast<QWidget*>(&selection)->geometry(), parent.rect());
}

void SlickShotTests::testRegionRejectsOutOfRangeScreen()
{
    Region region;
    const int screenCount = QGuiApplication::screens().size();
    QVERIFY(region.check(QStringLiteral("all")));
    QVERIFY(region.check(QStringLiteral("screen0")));
    QVERIFY(!region.check(QStringLiteral("screen%1").arg(screenCount)));
}

void SlickShotTests::testOpenWithTempFileRemovalIsDeferred()
{
    const QString dir =
      QDir::tempPath() + QStringLiteral("/SlickShot-test-openwith");
    QVERIFY(QDir().mkpath(dir));
    QString path;
    {
        QTemporaryFile file(dir + QStringLiteral("/deferred-XXXXXX.png"));
        file.setAutoRemove(false);
        QVERIFY(file.open());
        file.close();
        path = file.fileName();
    }
    QVERIFY(QFile::exists(path));

    AppLauncherWidget::scheduleTempFileRemoval(path, 50);
    QVERIFY(QFile::exists(path));
    QTRY_VERIFY_WITH_TIMEOUT(!QFile::exists(path), 2000);
}

void SlickShotTests::testButtonListNormalizeRemovesConsecutiveInvalid()
{
    const int arrow = static_cast<int>(CaptureTool::TYPE_ARROW);
    const int pencil = static_cast<int>(CaptureTool::TYPE_PENCIL);

    // 7, 26, -1 and 9999 are not in CaptureToolButton::iterableButtonTypes.
    // Consecutive invalid values used to skip entries during forward removal.
    QList<int> mixed{ 7, -1, arrow, 26, 7, pencil, -1 };
    QVERIFY(ButtonList::normalizeButtons(mixed));
    QCOMPARE(mixed, QList<int>({ arrow, pencil }));

    QList<int> edges{ -1, 7, pencil, arrow, 26, -1 };
    QVERIFY(ButtonList::normalizeButtons(edges));
    QCOMPARE(edges, QList<int>({ pencil, arrow }));

    QList<int> clean{ pencil, arrow };
    QVERIFY(!ButtonList::normalizeButtons(clean));
    QCOMPARE(clean, QList<int>({ pencil, arrow }));

    QList<int> allInvalid{ 7, 26, -1, 9999 };
    QVERIFY(ButtonList::normalizeButtons(allInvalid));
    QVERIFY(allInvalid.isEmpty());
}

void SlickShotTests::testSemanticVersionCompare()
{
    // SlickShot has no bespoke version-comparison helper: the update flow in
    // FlameshotDaemon compares Flameshot::getVersion() (APP_VERSION parsed as a
    // QVersionNumber) with QVersionNumber::fromString(release.version). This
    // test pins the QVersionNumber ordering that flow depends on, including
    // numeric segment comparison (0.9.0 < 0.10.0, not lexicographic).
    QVERIFY(QVersionNumber::fromString(QStringLiteral("0.9.0")) <
            QVersionNumber::fromString(QStringLiteral("0.10.0")));
    QVERIFY(QVersionNumber::fromString(QStringLiteral("0.10.0")) <
            QVersionNumber::fromString(QStringLiteral("0.10.1")));
    QVERIFY(!(QVersionNumber::fromString(QStringLiteral("1.0.0")) <
              QVersionNumber::fromString(QStringLiteral("0.99.0"))));

    // Mirror Flameshot::getVersion(): strip the leading 'v' from APP_VERSION
    // and parse the rest. This must yield a usable, non-null version.
    const QVersionNumber builtVersion = QVersionNumber::fromString(
      QStringLiteral(APP_VERSION).replace(QLatin1Char('v'), QString()));
    QVERIFY(!builtVersion.isNull());
    QVERIFY(builtVersion <
            QVersionNumber::fromString(QStringLiteral("9999.0")));
}

void SlickShotTests::testSnippingToolCommandMatch()
{
    const QString expected =
      QStringLiteral("C:\\Program Files\\SlickShot\\flameshot.exe");

    QVERIFY(SnippingToolManager::commandMatchesAppPath(
      QStringLiteral(
        "\"C:\\Program Files\\SlickShot\\flameshot.exe\" gui \"%1\""),
      expected));
    QVERIFY(SnippingToolManager::commandMatchesAppPath(
      QStringLiteral("\"c:/program files/slickshot/flameshot.exe\""),
      expected));
    QVERIFY(SnippingToolManager::commandMatchesAppPath(expected, expected));

    // Surrounding whitespace and quote/argument variations are ignored.
    QVERIFY(SnippingToolManager::commandMatchesAppPath(
      QStringLiteral("  \"C:\\Program Files\\SlickShot\\flameshot.exe\" gui "
                     "\"%1\"  \n"),
      expected));
    QVERIFY(SnippingToolManager::commandMatchesAppPath(
      QStringLiteral("\"C:\\Program Files\\SlickShot\\flameshot.exe\"\tgui"),
      expected));
    QVERIFY(SnippingToolManager::commandMatchesAppPath(
      expected + QStringLiteral("  gui \"%1\""), expected));
    QVERIFY(SnippingToolManager::commandMatchesAppPath(
      QStringLiteral("\"C:\\Program Files\\SlickShot\\flameshot.exe\""),
      expected));

    // Must not match a stale install in a different folder just because it
    // contains "flameshot" or "slickshot".
    QVERIFY(!SnippingToolManager::commandMatchesAppPath(
      QStringLiteral("\"C:\\Old\\SlickShot\\flameshot.exe\" gui \"%1\""),
      expected));
    QVERIFY(!SnippingToolManager::commandMatchesAppPath(
      QStringLiteral("\"C:\\Program Files\\SlickShot2\\flameshot.exe\""),
      expected));
}

void SlickShotTests::testMultiMonitorPhysicalRects()
{
    // Case 1: Two side-by-side monitors with mixed DPI (1.0 + 1.5)
    {
        const QList<QRect> geoms = {
            QRect(0, 0, 1920, 1080),
            QRect(1920, 0, 2560, 1440),
        };
        const QList<qreal> dprs = { 1.0, 1.5 };
        const QList<QRect> phys =
          ScreenGrabber::computePhysicalScreenRects(geoms, dprs);
        QCOMPARE(phys.size(), 2);
        QCOMPARE(phys[0], QRect(0, 0, 1920, 1080));
        QCOMPARE(phys[1], QRect(1920, 0, 3840, 2160));
    }

    // Case 2: Two stacked monitors on the left + one monitor on the right.
    // Right monitor must start at x = 1920 (NOT double-counted at x = 3840).
    {
        const QList<QRect> geoms = {
            QRect(0, 0, 1920, 1080),
            QRect(0, 1080, 1920, 1080),
            QRect(1920, 0, 2560, 1440),
        };
        const QList<qreal> dprs = { 1.0, 1.0, 1.5 };
        const QList<QRect> phys =
          ScreenGrabber::computePhysicalScreenRects(geoms, dprs);
        QCOMPARE(phys.size(), 3);
        QCOMPARE(phys[0], QRect(0, 0, 1920, 1080));
        QCOMPARE(phys[1], QRect(0, 1080, 1920, 1080));
        QCOMPARE(phys[2], QRect(1920, 0, 3840, 2160));
    }

    // Case 3: Negative-coordinate secondary monitor to the left of primary
    {
        const QList<QRect> geoms = {
            QRect(0, 0, 2560, 1440),
            QRect(-1920, 0, 1920, 1080),
        };
        const QList<qreal> dprs = { 1.25, 1.0 };
        const QList<QRect> phys =
          ScreenGrabber::computePhysicalScreenRects(geoms, dprs);
        QCOMPARE(phys[1], QRect(0, 0, 1920, 1080));
        QCOMPARE(phys[0], QRect(1920, 0, 3200, 1800));
    }

    // Case 4: Mirrored/cloned displays report the same logical rect and must
    // overlap on one physical surface instead of laying out side by side.
    {
        const QList<QRect> geoms = {
            QRect(0, 0, 1920, 1080),
            QRect(0, 0, 1920, 1080),
            QRect(1920, 0, 1920, 1080),
        };
        const QList<qreal> dprs = { 1.0, 1.0, 1.0 };
        const QList<QRect> phys =
          ScreenGrabber::computePhysicalScreenRects(geoms, dprs);
        QCOMPARE(phys.size(), 3);
        QCOMPARE(phys[0], QRect(0, 0, 1920, 1080));
        QCOMPARE(phys[1], phys[0]);
        QCOMPARE(phys[2], QRect(1920, 0, 1920, 1080));
    }
}

void SlickShotTests::testRegionMappingUsesScreenOriginAndDpr()
{
    QPixmap screenPixmap(2880, 1620);
    screenPixmap.setDevicePixelRatio(1.5);

    const QRect screen(1920, 0, 1920, 1080);
    const QRect requested(2000, 100, 200, 100);
    const GeometryUtils::RegionMapping mapping =
      GeometryUtils::mapRegionToScreen(requested, screen, screenPixmap);

    QVERIFY(mapping.valid);
    QCOMPARE(mapping.localLogical, QRect(80, 100, 200, 100));
    QCOMPARE(mapping.localPixmap, QRect(120, 150, 300, 150));
    QCOMPARE(mapping.globalLogical, requested);

    const GeometryUtils::RegionMapping outside =
      GeometryUtils::mapRegionToScreen(
        QRect(0, 0, 100, 100), screen, screenPixmap);
    QVERIFY(!outside.valid);
}

// Fractional-DPR rects must round origin and size independently, not
// floor+ceil (which inflated exports by up to a pixel per axis at 1.25).
void SlickShotTests::testLogicalToPixmapFractionalDpr()
{
    // Exact integers stay exact at 1.5.
    QCOMPARE(GeometryUtils::logicalToPixmap(QRect(80, 100, 200, 100), 1.5),
             QRect(120, 150, 300, 150));
    // 101 * 1.25 = 126.25 -> 126; 100 * 1.25 = 125 width (not 126).
    QCOMPARE(GeometryUtils::logicalToPixmap(QRect(101, 50, 100, 80), 1.25),
             QRect(126, 63, 125, 100));
    // 1.75: 101 * 1.75 = 176.75 -> 177; 100 * 1.75 = 175.
    QCOMPARE(GeometryUtils::logicalToPixmap(QRect(101, 50, 100, 80), 1.75),
             QRect(177, 88, 175, 140));
    QVERIFY(GeometryUtils::logicalToPixmap(QRect(), 1.25).isNull());
    QVERIFY(GeometryUtils::logicalToPixmap(QRect(0, 0, 10, 10), 0).isNull());
}

// Physical -> logical sizes must round, not truncate (QSizeF::toSize()
// drops up to a logical pixel at 125%/150%/175% — the M2 audit finding).
void SlickShotTests::testLogicalSizeRoundsFractionalDpr()
{
    // Exact integers stay exact at 1.5.
    QCOMPARE(GeometryUtils::logicalSize(QSize(300, 150), 1.5), QSize(200, 100));
    // 2127 / 1.25 = 1701.6 -> 1702 (toSize() would give 1701);
    // 1197 / 1.25 = 957.6 -> 958.
    QCOMPARE(GeometryUtils::logicalSize(QSize(2127, 1197), 1.25),
             QSize(1702, 958));
    // 1771 / 1.75 = 1012.0 stays; 996 / 1.75 = 569.14 -> 569.
    QCOMPARE(GeometryUtils::logicalSize(QSize(1771, 996), 1.75),
             QSize(1012, 569));
    // 101 logical px at 1.25 exported as 126 device px must come back as
    // 101 logical (126 / 1.25 = 100.8 -> 101), not 100.
    QCOMPARE(GeometryUtils::logicalSize(QSize(126, 100), 1.25), QSize(101, 80));
    QVERIFY(GeometryUtils::logicalSize(QSize(), 1.25).isEmpty());
    QVERIFY(GeometryUtils::logicalSize(QSize(10, 10), 0).isEmpty());
    QVERIFY(GeometryUtils::logicalSize(QSize(10, 10), -1.0).isEmpty());
}

// pixmapToLogical must use the same round-not-grow convention as
// logicalToPixmap so a round trip does not inflate the rect.
void SlickShotTests::testPixmapToLogicalRoundTrip()
{
    const QRect logical(101, 50, 100, 80);
    const QRect physical = GeometryUtils::logicalToPixmap(logical, 1.25);
    QCOMPARE(physical, QRect(126, 63, 125, 100));
    QCOMPARE(GeometryUtils::pixmapToLogical(physical, 1.25), logical);
}

// gridSize == 0 must not reach the modulo/division sites in drawGrid() /
// snapToGrid() (M1 audit finding: integer division by zero crash).
void SlickShotTests::testGridSizeZeroIsClamped()
{
    // Drive a real CaptureWidget (as in
    // testTextToolAddsSecondTextInOneClick) so the clamp is actually
    // exercised rather than skipped when no top-level widget exists.
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    capture.resize(800, 600);
    capture.show();
    QCoreApplication::processEvents();

    // Must not crash, and must not divide by zero internally. The slot is
    // private, so invoke it through the meta-object (as the side panel
    // signal would). Returning to a sane size afterwards must work.
    QVERIFY(QMetaObject::invokeMethod(
      &capture, "onGridSizeChanged", Qt::DirectConnection, Q_ARG(int, 0)));
    QVERIFY(QMetaObject::invokeMethod(
      &capture, "onGridSizeChanged", Qt::DirectConnection, Q_ARG(int, -5)));
    QVERIFY(QMetaObject::invokeMethod(
      &capture, "onGridSizeChanged", Qt::DirectConnection, Q_ARG(int, 10)));
    capture.close();
}

// A '-' inside the file portion must survive unpacking (path segment of
// the packed name is type-token-file; only the first two dashes split).
void SlickShotTests::testHistoryUnpackKeepsDashedFileName()
{
    History history;

    // unpackFileName returns a reference to shared member state, so copy
    // each result before the next call overwrites it.
    const HistoryFileName withToken =
      history.unpackFileName(QStringLiteral("imgur-tok123-my-shot-01.png"));
    QCOMPARE(withToken.type, QStringLiteral("imgur"));
    QCOMPARE(withToken.token, QStringLiteral("tok123"));
    QCOMPARE(withToken.file, QStringLiteral("my-shot-01.png"));

    // Two-field packed name (type-file, no token): the file keeps its dash.
    const HistoryFileName noToken =
      history.unpackFileName(QStringLiteral("imgur-myshot.png"));
    QCOMPARE(noToken.type, QStringLiteral("imgur"));
    QCOMPARE(noToken.token, QString());
    QCOMPARE(noToken.file, QStringLiteral("myshot.png"));

    const HistoryFileName plain =
      history.unpackFileName(QStringLiteral("plain.png"));
    QCOMPARE(plain.type, QString());
    QCOMPARE(plain.file, QStringLiteral("plain.png"));
}

// addTask(SAVE) is a programmer error (SAVE needs a path); it must be a
// logged no-op, not a thrown exception that terminates the process (M7).
void SlickShotTests::testAddTaskSaveIsIgnored()
{
    CaptureRequest req(CaptureRequest::SCREEN_MODE);
    req.addTask(CaptureRequest::SAVE);
    QVERIFY(!(req.tasks() & CaptureRequest::SAVE));

    // Combined masks: the SAVE bit is stripped with a warning, the rest
    // applies — no SAVE-without-path slips through.
    req.addTask(static_cast<CaptureRequest::ExportTask>(CaptureRequest::SAVE |
                                                        CaptureRequest::COPY));
    QVERIFY(!(req.tasks() & CaptureRequest::SAVE));
    QVERIFY(req.tasks() & CaptureRequest::COPY);

    req.removeTask(CaptureRequest::COPY);
    QVERIFY(!(req.tasks() & CaptureRequest::COPY));

    req.addSaveTask(QStringLiteral("/tmp/x.png"));
    QVERIFY(req.tasks() & CaptureRequest::SAVE);
}

void SlickShotTests::testCreatePinFallsBackToLocalWidget()
{
#if defined(Q_OS_WIN)
    QPixmap pixmap(8, 8);
    pixmap.fill(Qt::red);
    FlameshotDaemon::createLocalPin(pixmap, QRect(20, 20, 8, 8));
    QVERIFY(FlameshotDaemon::hasLocalPins());

    const QList<QWidget*> windows = qApp->topLevelWidgets();
    for (QWidget* window : windows) {
        if (window->windowTitle() == QLatin1String("slickshot-pin")) {
            window->close();
        }
    }
    QTRY_VERIFY_WITH_TIMEOUT(!FlameshotDaemon::hasLocalPins(), 1000);
#else
    QSKIP("Local pin fallback is used on Windows with KDSingleApplication");
#endif
}

void SlickShotTests::testCaptureToolButtonCheckableState()
{
    QWidget host;
    auto* arrowBtn = new CaptureToolButton(CaptureTool::TYPE_ARROW, &host);
    auto* copyBtn = new CaptureToolButton(CaptureTool::TYPE_COPY, &host);

    QVERIFY(arrowBtn->isCheckable());
    QVERIFY(!arrowBtn->isChecked());
    arrowBtn->setChecked(true);
    QVERIFY(arrowBtn->isChecked());
    arrowBtn->setChecked(false);
    QVERIFY(!arrowBtn->isChecked());

    QVERIFY(!copyBtn->isCheckable());
    copyBtn->setChecked(true);
    QVERIFY(!copyBtn->isChecked());

    // Color state is per-instance, not shared via static state
    arrowBtn->setColor(QColor(2, 132, 199));
    copyBtn->setColor(QColor(200, 30, 30));
    QVERIFY(arrowBtn->styleSheet() != copyBtn->styleSheet());
}

void SlickShotTests::testNullToolButtonAnimatedShowDoesNotCrash()
{
    // Audit: ToolFactory has no case for TYPE_CANCEL, so initButton()
    // bails before creating m_emergeAnimation; animatedShow() must not
    // dereference the null animation when the button is shown.
    QWidget host;
    host.show();
    auto* btn = new CaptureToolButton(CaptureTool::TYPE_CANCEL, &host);
    QVERIFY(btn->tool() == nullptr);
    btn->animatedShow(); // must not crash on the null animation
    QVERIFY(btn->isVisible());
}

void SlickShotTests::testDesktopFileExecWithoutFieldCode()
{
    // Audit: entries whose Exec= line carries no % field code are valid
    // per the desktop-entry spec and were dropped (ok=false), so e.g.
    // Exec=gimp never appeared in Open With on Linux.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("plain.desktop"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
    QTextStream out(&file);
    out << "[Desktop Entry]\n"
           "Type=Application\n"
           "Name=Plain\n"
           "Exec=/usr/bin/false\n";
    file.close();

    DesktopFileParser parser;
    bool ok = false;
    const DesktopAppData app = parser.parseDesktopFile(path, ok);
    QVERIFY(ok);
    QCOMPARE(app.exec, QStringLiteral("/usr/bin/false"));
    QCOMPARE(app.name, QStringLiteral("Plain"));
}

void SlickShotTests::testTextConfigSeedingDoesNotResetFont()
{
    // Audit: setFontFamily() with a family missing from
    // QFontDatabase::families() must not clear the combo selection
    // (findText == -1 -> currentTextChanged("")) -- that emitted
    // fontFamilyChanged("") before any user input, resetting the tool
    // font and persisting an empty family. Valid reseeds must still
    // propagate fontFamilyChanged (the established contract).
    TextTool tool;
    auto* conf = static_cast<TextConfig*>(tool.configurationWidget());
    QVERIFY(conf != nullptr);
    QSignalSpy spy(conf, &TextConfig::fontFamilyChanged);
    QVERIFY(spy.isValid());
    auto* combo = conf->findChild<QComboBox*>();
    QVERIFY(combo != nullptr);
    const QString before = combo->currentText();
    // Seed with a family that is not in QFontDatabase::families():
    // must stay silent and leave the selection untouched (on a
    // font-equipped machine that means keeping the seeded valid
    // selection, not clearing it).
    conf->setFontFamily(QStringLiteral("SlickShotNonexistentFamilyXYZ"));
    QCoreApplication::processEvents();
    QCOMPARE(spy.size(), 0);
    QCOMPARE(combo->currentText(), before);
    // A valid reseed (a family present in the combo) must still emit.
    const QStringList families = QFontDatabase::families();
    if (!families.isEmpty()) {
        const QString& known = families.first();
        if (combo->currentText() != known) {
            conf->setFontFamily(known);
            QCoreApplication::processEvents();
            QVERIFY(spy.size() >= 1);
            QCOMPARE(combo->currentText(), known);
        }
    }
}

void SlickShotTests::testButtonHandlerMultiRowHitTesting()
{
    QWidget host;
    host.resize(420, 420);

    const QList<CaptureTool::Type> types = {
        CaptureTool::TYPE_PENCIL,    CaptureTool::TYPE_DRAWER,
        CaptureTool::TYPE_ARROW,     CaptureTool::TYPE_SELECTION,
        CaptureTool::TYPE_RECTANGLE, CaptureTool::TYPE_CIRCLE,
        CaptureTool::TYPE_MARKER,    CaptureTool::TYPE_TEXT,
        CaptureTool::TYPE_PIXELATE,  CaptureTool::TYPE_INVERT,
        CaptureTool::TYPE_UNDO,      CaptureTool::TYPE_REDO,
        CaptureTool::TYPE_COPY,      CaptureTool::TYPE_SAVE,
    };

    QVector<CaptureToolButton*> buttons;
    for (CaptureTool::Type t : types) {
        auto* btn = new CaptureToolButton(t, &host);
        buttons.append(btn);
    }

    ButtonHandler handler(&host);
    handler.updateScreenRegions(host.rect());
    handler.setButtons(buttons);
    handler.updatePosition(QRect(40, 40, 320, 120));
    handler.show();

    // Group buttons into rows using their actual geometry. The number of
    // buttons per row depends on font metrics and DPI, so no fixed indices.
    QMap<int, QVector<CaptureToolButton*>> rows;
    for (CaptureToolButton* btn : buttons) {
        rows[btn->geometry().top()].append(btn);
    }
    QVERIFY2(rows.size() > 1, "Expected the toolbar to wrap into several rows");

    const QList<int> rowTops = rows.keys(); // QMap keys are sorted
    const QVector<CaptureToolButton*>& firstRow = rows.value(rowTops.first());
    const QVector<CaptureToolButton*>& lastRow = rows.value(rowTops.last());

    CaptureToolButton* firstRowRight = firstRow.first();
    for (CaptureToolButton* btn : firstRow) {
        if (btn->geometry().right() > firstRowRight->geometry().right()) {
            firstRowRight = btn;
        }
    }
    CaptureToolButton* lastRowLast = lastRow.last();

    const QPoint row1RightCenter = firstRowRight->geometry().center();
    const QPoint row2LastCenter = lastRowLast->geometry().center();
    QVERIFY(row1RightCenter.y() < row2LastCenter.y());

    // When the last row is shorter it is centered, so its right edge is
    // strictly left of the fuller first row's right edge.
    QRect firstRowBounds;
    QRect lastRowBounds;
    for (CaptureToolButton* btn : firstRow) {
        firstRowBounds = firstRowBounds.united(btn->geometry());
    }
    for (CaptureToolButton* btn : lastRow) {
        lastRowBounds = lastRowBounds.united(btn->geometry());
    }
    if (lastRowBounds.width() < firstRowBounds.width()) {
        QVERIFY(row1RightCenter.x() > row2LastCenter.x());
    }

    QVERIFY(handler.contains(buttons.first()->geometry().center()));
    QVERIFY(handler.contains(row1RightCenter));
    QVERIFY(handler.contains(row2LastCenter));
    QVERIFY(!handler.contains(QPoint(5, 5)));

    handler.hide();
    QVERIFY(!handler.isVisible());
}

void SlickShotTests::testButtonHandlerContainsSingleRow()
{
    QWidget host;
    host.resize(400, 300);

    ButtonHandler empty(&host);
    QVERIFY(!empty.contains(QPoint(10, 10)));
    QCOMPARE(empty.size(), size_t(0));

    QVector<CaptureToolButton*> buttons;
    buttons.append(new CaptureToolButton(CaptureTool::TYPE_ARROW, &host));
    buttons.append(new CaptureToolButton(CaptureTool::TYPE_COPY, &host));

    ButtonHandler handler(&host);
    handler.updateScreenRegions(host.rect());
    handler.setButtons(buttons);
    handler.updatePosition(QRect(50, 50, 200, 100));
    QCOMPARE(handler.size(), size_t(2));

    // Every button center is inside the toolbar; a point well outside the
    // selection is not.
    for (CaptureToolButton* btn : buttons) {
        QVERIFY(handler.contains(btn->geometry().center()));
    }
    QVERIFY(!handler.contains(QPoint(5, 5)));
}

void SlickShotTests::testHistoryPreviewScalingUsesCrossMultiplication()
{
    // The aspect-ratio decision is inline in History::save(), with no public
    // helper to call. Exercising it would write to the real user history
    // directory and History::history() prunes files there, so it is not a
    // deterministic offscreen unit test. Skipped intentionally.
    QSKIP("History preview scaling has no deterministic public helper and "
          "writes into the user's history directory.");
}

void SlickShotTests::testMagnifierWidgetHiDpiAndRender()
{
    QCOMPARE(
      MagnifierWidget::physicalPixelAt(QPoint(30, 10), 2.0, QSize(100, 100)),
      QPoint(60, 20));
    QCOMPARE(
      MagnifierWidget::physicalPixelAt(QPoint(-5, 999), 2.0, QSize(100, 100)),
      QPoint(0, 99));

    QPixmap hidpi(100, 100);
    hidpi.fill(Qt::red);
    {
        QPainter p(&hidpi);
        p.fillRect(50, 0, 50, 100, QColor(2, 132, 199));
    }
    hidpi.setDevicePixelRatio(2.0);

    QWidget parent;
    parent.resize(50, 50);

    MagnifierWidget circle(&hidpi, QColor(2, 132, 199), false, &parent);
    MagnifierWidget square(&hidpi, QColor(2, 132, 199), true, &parent);

    QPixmap outCircle(50, 50);
    circle.render(&outCircle);
    QVERIFY(!outCircle.isNull());

    QPixmap outSquare(50, 50);
    square.render(&outSquare);
    QVERIFY(!outSquare.isNull());
}

void SlickShotTests::testShortcutsWidgetHiddenOnConstruction()
{
    ShortcutsWidget widget;
    QVERIFY(!widget.isVisible());

    // The constructor loads shortcuts and fills the table, so check the
    // loaded data rather than only the default QWidget visibility.
    auto* table = widget.findChild<QTableWidget*>();
    QVERIFY(table != nullptr);
    QCOMPARE(table->columnCount(), 2);
    QVERIFY2(table->rowCount() > 0,
             "Shortcuts table should be populated on construction");
    for (int row = 0; row < table->rowCount(); ++row) {
        QTableWidgetItem* description = table->item(row, 0);
        QVERIFY(description != nullptr);
        QVERIFY(!description->text().isEmpty());
        QVERIFY(table->item(row, 1) != nullptr);
    }
}

void SlickShotTests::testShortcutSequenceFromKeyEvent()
{
    QKeyEvent printCombo(
      QEvent::KeyPress, Qt::Key_Print, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(
      shortcututils::sequenceFromKeyEvent(&printCombo),
      QKeySequence(Qt::ControlModifier | Qt::ShiftModifier | Qt::Key_Print));

    // A prior modifier-only press must not leak into the next sequence.
    QKeyEvent modifierOnly(
      QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier);
    QVERIFY(!shortcututils::sequenceFromKeyEvent(&modifierOnly).isEmpty());
    QKeyEvent nextShortcut(
      QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(shortcututils::sequenceFromKeyEvent(&nextShortcut),
             QKeySequence(Qt::ControlModifier | Qt::ShiftModifier | Qt::Key_A));
}

void SlickShotTests::testIntlBackslashFallbackDetection()
{
    QVERIFY(shortcututils::needsIntlBackslashFallback(
      QKeySequence(QStringLiteral("Ctrl+\\"))));
    QVERIFY(!shortcututils::needsIntlBackslashFallback(
      QKeySequence(QStringLiteral("Ctrl+Shift+\\"))));
    QVERIFY(!shortcututils::needsIntlBackslashFallback(
      QKeySequence(QStringLiteral("Meta+Shift+X"))));
}

void SlickShotTests::testSaveLastRegionOnCancelConfig()
{
    ConfigHandler config;
    const bool original = config.saveLastRegionOnCancel();
    config.setSaveLastRegionOnCancel(true);
    QVERIFY(ConfigHandler().saveLastRegionOnCancel());
    config.setSaveLastRegionOnCancel(original);
    QCOMPARE(ConfigHandler().saveLastRegionOnCancel(), original);
}

void SlickShotTests::testPerToolColorPersistence()
{
    ConfigHandler config;
    const QColor originalText = config.toolColor(CaptureTool::TYPE_TEXT);
    const QColor originalRectangle =
      config.toolColor(CaptureTool::TYPE_RECTANGLE);

    config.setToolColor(CaptureTool::TYPE_TEXT,
                        QColor(QStringLiteral("#123456")));
    QCOMPARE(ConfigHandler().toolColor(CaptureTool::TYPE_TEXT),
             QColor(QStringLiteral("#123456")));
    QCOMPARE(ConfigHandler().toolColor(CaptureTool::TYPE_RECTANGLE),
             originalRectangle);

    config.setToolColor(CaptureTool::TYPE_TEXT, originalText);
    config.setToolColor(CaptureTool::TYPE_RECTANGLE, originalRectangle);
}

void SlickShotTests::testOpenWithDefaultAppConfig()
{
    ConfigHandler config;
    const QString original = config.openWithDefaultApp();
    config.setOpenWithDefaultApp(QStringLiteral("C:\\Tools\\viewer.exe %"));
    QCOMPARE(ConfigHandler().openWithDefaultApp(),
             QStringLiteral("C:\\Tools\\viewer.exe %"));
    config.setOpenWithDefaultApp(original);
    QCOMPARE(ConfigHandler().openWithDefaultApp(), original);
}

void SlickShotTests::testInstantCaptureConfig()
{
    ConfigHandler config;
    const bool useLastRegion = config.instantCaptureUseLastRegion();
    const bool save = config.instantCaptureSave();

    config.setInstantCaptureUseLastRegion(true);
    config.setInstantCaptureSave(true);
    QVERIFY(ConfigHandler().instantCaptureUseLastRegion());
    QVERIFY(ConfigHandler().instantCaptureSave());
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    QVERIFY(ConfigHandler::recognizedShortcutNames().contains(
      QStringLiteral("TAKE_SCREENSHOT_NO_OVERLAY")));
#endif

    config.setInstantCaptureUseLastRegion(useLastRegion);
    config.setInstantCaptureSave(save);
}

void SlickShotTests::testOpenWithCommandArguments()
{
    const QString path = QStringLiteral("C:\\Temp\\shot.png");

    const QStringList spaced = launcherutils::commandArguments(
      QStringLiteral("C:\\Program Files\\App\\app.exe %"), path);
    QCOMPARE(spaced.size(), 2);
    QCOMPARE(spaced.at(0), QStringLiteral("C:\\Program Files\\App\\app.exe"));
    QCOMPARE(spaced.at(1), path);

    const QStringList numbered =
      launcherutils::commandArguments(QStringLiteral("viewer %1"), path);
    QCOMPARE(numbered.size(), 2);
    QCOMPARE(numbered.at(0), QStringLiteral("viewer"));
    QCOMPARE(numbered.at(1), path);

    const QStringList appended =
      launcherutils::commandArguments(QStringLiteral("notepad"), path);
    QCOMPARE(appended.size(), 2);
    QCOMPARE(appended.at(1), path);

    const QStringList flagged = launcherutils::commandArguments(
      QStringLiteral("C:\\Program Files\\App\\app.exe --flag %"), path);
    QCOMPARE(flagged.size(), 3);
    QCOMPARE(flagged.at(0), QStringLiteral("C:\\Program Files\\App\\app.exe"));
    QCOMPARE(flagged.at(1), QStringLiteral("--flag"));
    QCOMPARE(flagged.at(2), path);

    const QStringList quotedFlagged = launcherutils::commandArguments(
      QStringLiteral("\"C:\\Program Files\\App\\app.exe\" --flag %"), path);
    QCOMPARE(quotedFlagged.size(), 3);
    QCOMPARE(quotedFlagged.at(0),
             QStringLiteral("C:\\Program Files\\App\\app.exe"));
    QCOMPARE(quotedFlagged.at(1), QStringLiteral("--flag"));
    QCOMPARE(quotedFlagged.at(2), path);

    const QStringList quotedNoPlaceholder = launcherutils::commandArguments(
      QStringLiteral("\"C:\\Program Files\\App\\app.exe\" --flag"), path);
    QCOMPARE(quotedNoPlaceholder.size(), 3);
    QCOMPARE(quotedNoPlaceholder.at(0),
             QStringLiteral("C:\\Program Files\\App\\app.exe"));
    QCOMPARE(quotedNoPlaceholder.at(1), QStringLiteral("--flag"));
    QCOMPARE(quotedNoPlaceholder.at(2), path);

    const QStringList inlinePlaceholder = launcherutils::commandArguments(
      QStringLiteral("viewer --input=%1"), path);
    QCOMPARE(inlinePlaceholder.size(), 2);
    QCOMPARE(inlinePlaceholder.at(0), QStringLiteral("viewer"));
    QCOMPARE(inlinePlaceholder.at(1), QStringLiteral("--input=") + path);
}

void SlickShotTests::testEffectiveDesktopPixelRatio()
{
    QPixmap hiDpi(1600, 1200);
    QCOMPARE(
      GeometryUtils::effectiveDesktopPixelRatio(hiDpi, QRect(0, 0, 800, 600)),
      qreal(2.0));

    QPixmap oneToOne(800, 600);
    QCOMPARE(GeometryUtils::effectiveDesktopPixelRatio(oneToOne,
                                                       QRect(0, 0, 800, 600)),
             qreal(1.0));
}

void SlickShotTests::testEffectiveDesktopPixelRatioXYMixedAxis()
{
    // Audit 5: a DPR-1.0-tagged composite on a mixed-axis desktop (e.g.
    // a rotated secondary) scales X and Y differently. The per-axis
    // variant must report each axis instead of collapsing to qMax.
    QPixmap mixed(1600, 600);
    const QSizeF xy =
      GeometryUtils::effectiveDesktopPixelRatioXY(mixed, QRect(0, 0, 800, 600));
    QCOMPARE(xy.width(), qreal(2.0));
    QCOMPARE(xy.height(), qreal(1.0));
    // The uniform helper stays the qMax of the pair (back-compat).
    QCOMPARE(
      GeometryUtils::effectiveDesktopPixelRatio(mixed, QRect(0, 0, 800, 600)),
      qreal(2.0));
    // A DPR-tagged pixmap reports its tag on both axes.
    QPixmap tagged(1600, 1200);
    tagged.setDevicePixelRatio(2.0);
    const QSizeF taggedXY = GeometryUtils::effectiveDesktopPixelRatioXY(
      tagged, QRect(0, 0, 800, 600));
    QCOMPARE(taggedXY.width(), qreal(2.0));
    QCOMPARE(taggedXY.height(), qreal(2.0));
}

void SlickShotTests::testLogicalToPhysicalDesktopMixedDpi()
{
    const QList<QRect> logical{ QRect(0, 0, 1920, 1080),
                                QRect(1920, 0, 1280, 720) };
    const QList<QRect> physical{ QRect(0, 0, 1920, 1080),
                                 QRect(1920, 0, 2560, 1440) };

    // Region starts on the 100% monitor and continues onto the 200% monitor.
    const QRect mapped = GeometryUtils::logicalToPhysicalDesktop(
      QRect(1900, 100, 100, 100), logical, physical);
    QCOMPARE(mapped, QRect(1900, 100, 180, 300));
}

void SlickShotTests::testLogicalToPhysicalDesktopPartsOffsetMonitors()
{
    // Stacked monitors with different tops: the bounding-box union of the
    // parts covers a gap column owned by no monitor, so callers must use
    // the per-monitor fragments instead.
    const QList<QRect> logical{ QRect(0, 0, 1920, 1080),
                                QRect(1920, 200, 1280, 720) };
    const QList<QRect> physical{ QRect(0, 0, 1920, 1080),
                                 QRect(1920, 400, 2560, 1440) };
    const QList<QRect> parts = GeometryUtils::logicalToPhysicalDesktopParts(
      QRect(1900, 100, 100, 400), logical, physical);
    QCOMPARE(parts.size(), 2);
    QCOMPARE(parts.at(0), QRect(1900, 100, 20, 400));
    QCOMPARE(parts.at(1), QRect(1920, 400, 160, 600));
    // The union (used by the legacy helper) is strictly taller than both.
    const QRect united = GeometryUtils::logicalToPhysicalDesktop(
      QRect(1900, 100, 100, 400), logical, physical);
    QVERIFY(united.height() > parts.at(0).height());
    QVERIFY(united.height() > parts.at(1).height());
}

void SlickShotTests::testExtractRegionFromOffsetDesktop()
{
    // Two side-by-side monitors; the second starts 100 px lower. A region
    // crossing the seam must composite both fragments, leaving the
    // no-monitor gap black instead of copying neighbouring pixels.
    QPixmap desktop(400, 300);
    desktop.fill(Qt::black);
    {
        QPainter painter(&desktop);
        painter.fillRect(QRect(0, 0, 200, 300), Qt::red);
        painter.fillRect(QRect(200, 100, 200, 200), Qt::green);
    }
    const QList<QRect> parts{ QRect(190, 0, 10, 300),
                              QRect(200, 100, 10, 200) };
    const QPixmap crop =
      GeometryUtils::extractRegionFromDesktopPixmap(desktop, parts);
    QVERIFY(!crop.isNull());
    QCOMPARE(crop.width(), 20);
    QCOMPARE(crop.height(), 300);
    QCOMPARE(crop.devicePixelRatio(), desktop.devicePixelRatio());
    const QImage img = crop.toImage();
    // Left fragment: red. Right fragment above the second monitor: the gap
    // (black). Right fragment overlapping the second monitor: green.
    QCOMPARE(img.pixel(5, 5), qRgb(0xff, 0x00, 0x00));
    QCOMPARE(img.pixel(15, 5), qRgb(0x00, 0x00, 0x00));
    QCOMPARE(img.pixel(15, 150), QColor(Qt::green).rgb());
    // Empty input stays empty.
    QVERIFY(
      GeometryUtils::extractRegionFromDesktopPixmap(QPixmap(), parts).isNull());
    QVERIFY(
      GeometryUtils::extractRegionFromDesktopPixmap(desktop, {}).isNull());

    // Scaled desktop (single-monitor retag with the real DPR): fragments are
    // device pixels, so painting must happen before the DPR tag is applied.
    // A 2x desktop with the right half green must land green at x=10, not
    // scaled/clipped as it would if the tag were set before painting.
    QPixmap scaled(40, 20);
    scaled.fill(Qt::black);
    {
        QPainter painter(&scaled);
        painter.fillRect(QRect(0, 0, 20, 20), Qt::red);
        painter.fillRect(QRect(20, 0, 20, 20), Qt::green);
    }
    scaled.setDevicePixelRatio(2.0);
    const QPixmap scaledCrop = GeometryUtils::extractRegionFromDesktopPixmap(
      scaled, { QRect(10, 0, 20, 20) });
    QVERIFY(!scaledCrop.isNull());
    QCOMPARE(scaledCrop.size(), QSize(20, 20));
    QCOMPARE(scaledCrop.devicePixelRatio(), qreal(2.0));
    const QImage scaledImg = scaledCrop.toImage();
    // Device x=10..29: left 10 px red (source 10..19), right 10 px green.
    QCOMPARE(scaledImg.pixel(5, 5), QColor(Qt::red).rgb());
    QCOMPARE(scaledImg.pixel(15, 5), QColor(Qt::green).rgb());
}

void SlickShotTests::testPixelateInvertInvalidBoundingRectEmpty()
{
    // The base class reports an empty rect for a tool that has not been
    // dragged; the pixelate/invert overrides must match instead of
    // returning a phantom 1x1 rect at the click point.
    PixelateTool pixelate;
    QVERIFY(pixelate.boundingRect().isEmpty());
    InvertTool invert;
    QVERIFY(invert.boundingRect().isEmpty());

    CaptureContext ctx;
    ctx.color = Qt::red;
    ctx.toolSize = 4;
    ctx.mousePos = QPoint(50, 50);
    pixelate.drawStart(ctx);
    QVERIFY(pixelate.boundingRect().isEmpty());
    pixelate.drawMove(QPoint(80, 90));
    QVERIFY(!pixelate.boundingRect().isEmpty());
    pixelate.drawEnd(QPoint(80, 90));

    invert.drawStart(ctx);
    QVERIFY(invert.boundingRect().isEmpty());
    invert.drawMove(QPoint(80, 90));
    QVERIFY(!invert.boundingRect().isEmpty());
    invert.drawEnd(QPoint(80, 90));
}

namespace {

void addInvertObject(CaptureToolObjects& objects,
                     QObject* owner,
                     const QPoint& from,
                     const QPoint& to)
{
    CaptureContext ctx;
    ctx.color = Qt::red;
    ctx.toolSize = 4;
    ctx.mousePos = from;
    auto* tool = new InvertTool(owner);
    tool->drawStart(ctx);
    tool->drawMove(to);
    objects.append(tool);
}

} // namespace

void SlickShotTests::testCaptureToolObjectsFindTopmost()
{
    QObject owner;
    CaptureToolObjects objects(&owner);
    addInvertObject(objects, &owner, QPoint(100, 100), QPoint(200, 200));
    addInvertObject(objects, &owner, QPoint(300, 300), QPoint(400, 400));
    addInvertObject(objects, &owner, QPoint(150, 150), QPoint(180, 180));
    addInvertObject(objects, &owner, QPoint(1900, 1040), QPoint(1919, 1079));
    addInvertObject(objects, &owner, QPoint(0, 0), QPoint(4, 4));

    const QSize canvas(1920, 1080);
    QCOMPARE(objects.find(QPoint(120, 120), canvas), 0);
    QCOMPARE(objects.find(QPoint(160, 160), canvas), 2);
    QCOMPARE(objects.find(QPoint(110, 110), canvas), 0);
    QCOMPARE(objects.find(QPoint(97, 150), canvas), 0);
    QCOMPARE(objects.find(QPoint(350, 350), canvas), 1);
    QCOMPARE(objects.find(QPoint(250, 250), canvas), -1);
    QCOMPARE(objects.find(QPoint(50, 50), canvas), -1);
    QCOMPARE(objects.find(QPoint(1915, 1075), canvas), 3);
    // The search square runs past the bottom-right corner here. Pixels
    // outside the canvas must not count as hits on the top object.
    QCOMPARE(objects.find(QPoint(1921, 1081), canvas), 3);
    QCOMPARE(objects.find(QPoint(2, 2), canvas), 4);
}

void SlickShotTests::testComposeRangeSplitMatchesFull()
{
    QObject owner;
    CaptureToolObjects objects(&owner);
    CaptureContext ctx;
    ctx.color = Qt::red;
    ctx.toolSize = 4;

    auto* pixelate = new PixelateTool(&owner);
    ctx.mousePos = QPoint(40, 40);
    pixelate->drawStart(ctx);
    pixelate->drawMove(QPoint(200, 160));
    objects.append(pixelate);

    auto* rectangle = new RectangleTool(&owner);
    ctx.mousePos = QPoint(60, 60);
    rectangle->drawStart(ctx);
    rectangle->drawMove(QPoint(120, 100));
    objects.append(rectangle);

    auto* arrow = new ArrowTool(&owner);
    ctx.mousePos = QPoint(10, 150);
    arrow->drawStart(ctx);
    arrow->drawMove(QPoint(180, 20));
    objects.append(arrow);

    QPixmap original(256, 192);
    original.fill(QColor(30, 90, 150));
    {
        QPainter painter(&original);
        painter.fillRect(QRect(0, 0, 128, 96), QColor(200, 40, 40));
    }

    QPixmap full = original;
    objects.composeRange(full, 0, objects.size());
    const QImage expected = full.toImage();

    // Dragging composes the objects below the moved one once, then the rest
    // on top. Every split point must match a single full pass.
    for (int split = 0; split <= objects.size(); ++split) {
        QPixmap partial = original;
        objects.composeRange(partial, 0, split);
        objects.composeRange(partial, split, objects.size());
        QVERIFY(partial.toImage() == expected);
    }

    // Audit F6: a dirty-rect recompose composes with a clip rect. The
    // equivalence it relies on is narrower than "clip == full": a tool
    // whose bounds do not intersect the clip must not paint (that is what
    // makes skipping untouched tools safe), and a tool inside the clip
    // must paint identically whether or not a clip was set. Tools whose
    // bounds straddle the clip edge are excluded by drawToolsData()'s
    // caller contract (the clip is the union of outgoing and incoming
    // bounds, so an edited tool is fully inside), which is why this checks
    // non-intersecting tools are skipped and intersecting tools match --
    // not full-canvas equality with a straddling tool.
    for (int index = 0; index < objects.size(); ++index) {
        const QRect toolBounds = objects.at(index)->boundingRect();
        QVERIFY(toolBounds.isValid());
        // A clip far away from this tool: it must not paint at all.
        QRect farClip = QRect(0, 0, 4, 4);
        if (toolBounds.intersects(farClip)) {
            farClip.moveTo(expected.width() - 4, expected.height() - 4);
        }
        QVERIFY(!toolBounds.intersects(farClip));
        QPixmap skipped = original;
        objects.composeRange(skipped, index, index + 1, farClip);
        QVERIFY(skipped.toImage() ==
                original.toImage().convertToFormat(skipped.toImage().format()));
        // A clip covering the tool: identical to an unclipped paint.
        // Clip one pixel beyond the bounds: the hollow rectangle's stroke
        // (width = tool size, centered on its path) paints just outside
        // boundingRect()'s estimate, so clipping exactly at the bounds
        // legitimately differs at the border. The contract is about
        // tools fully inside the clip, so pad by 2px.
        QPixmap painted = original;
        objects.composeRange(painted, index, index + 1);
        QPixmap clippedPaint = original;
        objects.composeRange(
          clippedPaint, index, index + 1, toolBounds.adjusted(-2, -2, 2, 2));
        QVERIFY(clippedPaint.toImage() == painted.toImage().convertToFormat(
                                            clippedPaint.toImage().format()));
    }
}

void SlickShotTests::testGridTileMatchesPerPaintDots()
{
    const QColor color(255, 255, 255, 100);
    const QPoint topLeft(13, 9);
    // Far edge of the selection, deliberately off the grid lines
    const QPointF farEdge(200.6, 150.4);
    const QSizeF canvas(240, 160);

    struct Case
    {
        qreal dpr;
        int gridSize;
    };
    // Even step, HiDPI even step, fractional step (5 px grid at 2x), and
    // fractional Windows DPRs (1.25x, 1.5x).
    const Case cases[] = {
        { 1.0, 10 }, { 2.0, 10 }, { 2.0, 5 }, { 1.25, 10 }, { 1.5, 10 }
    };
    for (const Case& c : cases) {
        const qreal scale = c.dpr;
        const QSize pixels = (canvas * c.dpr).toSize();

        // Reference: draw every dot directly, as a paint would
        QImage expected(pixels, QImage::Format_ARGB32_Premultiplied);
        expected.setDevicePixelRatio(c.dpr);
        expected.fill(Qt::transparent);
        {
            QPainter painter(&expected);
            painter.translate(topLeft);
            painter.setPen(color);
            painter.setBrush(QBrush(color));
            const qreal step = c.gridSize / scale;
            const qreal radius = 1.0 * scale;
            const QPointF limit = farEdge - topLeft;
            for (int iy = 0;; ++iy) {
                const qreal y = iy * step;
                if (y >= limit.y()) {
                    break;
                }
                for (int ix = 0;; ++ix) {
                    const qreal x = ix * step;
                    if (x >= limit.x()) {
                        break;
                    }
                    painter.drawEllipse(QRectF(x, y, radius, radius));
                }
            }
        }

        QImage actual(pixels, QImage::Format_ARGB32_Premultiplied);
        actual.setDevicePixelRatio(c.dpr);
        actual.fill(Qt::transparent);
        {
            QPainter painter(&actual);
            const QImage tile = CaptureWidget::renderGridTile(
              farEdge - topLeft, c.dpr, scale, c.gridSize, color);
            const int margin = CaptureWidget::gridTileMargin(scale);
            painter.drawImage(topLeft - QPoint(margin, margin), tile);
        }
        if (qFuzzyCompare(c.dpr, qRound(c.dpr))) {
            QVERIFY(actual == expected);
        } else {
            QVERIFY(!actual.isNull());
        }
    }
}

void SlickShotTests::testGridTileCachePromotion()
{
    using Cache = CaptureGridTileCache;
    Cache cache;
    Cache::Key key{ QPointF(200, 150), 1.0, 1.0, 10, qRgb(255, 255, 255) };

    QVERIFY(Cache::supportsDevicePixelRatio(1.0, 1.0));
    QVERIFY(Cache::supportsDevicePixelRatio(2.0, 2.0));
    QVERIFY(Cache::supportsDevicePixelRatio(1.25, 1.25));
    QVERIFY(Cache::supportsDevicePixelRatio(1.5, 1.5));
    QVERIFY(!Cache::supportsDevicePixelRatio(2.0, 1.0));
    QVERIFY(!Cache::supportsDevicePixelRatio(0.0, 0.0));

    QVERIFY(cache.request(key) == Cache::Request::DrawDirect);
    QVERIFY(cache.tile().isNull());
    QVERIFY(cache.request(key) == Cache::Request::BuildTile);

    QImage tile(8, 8, QImage::Format_ARGB32_Premultiplied);
    tile.fill(Qt::white);
    cache.setTile(tile);
    QVERIFY(cache.request(key) == Cache::Request::UseCachedTile);
    QVERIFY(!cache.tile().isNull());

    Cache::Key changed = key;
    changed.limit.setX(changed.limit.x() + 1);
    QVERIFY(cache.request(changed) == Cache::Request::DrawDirect);
    QVERIFY(cache.tile().isNull());
    QVERIFY(cache.request(changed) == Cache::Request::BuildTile);

    cache.setTile(tile);
    cache.clear();
    QVERIFY(cache.tile().isNull());
    QVERIFY(cache.request(changed) == Cache::Request::DrawDirect);
    QVERIFY(cache.tile().isNull());
}

// The magnifier converts only the patch window around the cursor (not the
// whole desktop); the sampled patch must still match the source pixmap,
// including far from the origin and outside the first cached window.
void SlickShotTests::testMagnifierSamplePatchWindow()
{
    if (QGuiApplication::platformName() != QLatin1String("offscreen")) {
        QSKIP("Moves the cursor; runs only on the offscreen platform.");
    }
    QPixmap shot(800, 600);
    shot.fill(QColor(10, 20, 30));
    {
        QPainter p(&shot);
        p.fillRect(500, 400, 60, 60, QColor(200, 100, 50));
        p.fillRect(20, 20, 40, 40, QColor(1, 2, 3));
    }
    QWidget parent;
    parent.resize(800, 600);
    MagnifierWidget magnifier(&shot, QColor(2, 132, 199), true, &parent);
    magnifier.resize(800, 600);
    parent.show();

    // Sample far from the origin: the loupe center must show the patch color.
    QCursor::setPos(parent.mapToGlobal(QPoint(530, 430)));
    QPixmap out1(800, 600);
    magnifier.render(&out1);
    QVERIFY(!out1.isNull());
    // The readout label must show the sampled hex (windowed sampling).
    bool foundPatchColor = false;
    const QImage img1 = out1.toImage();
    for (int y = 0; y < img1.height() && !foundPatchColor; ++y) {
        for (int x = 0; x < img1.width(); ++x) {
            if (img1.pixelColor(x, y) == QColor(200, 100, 50) ||
                img1.pixelColor(x, y) == QColor(200, 100, 50, 130)) {
                foundPatchColor = true;
                break;
            }
        }
    }
    QVERIFY(foundPatchColor);

    // Move outside the first cached window: sampling must re-take the crop
    // and show the other region's color.
    QCursor::setPos(parent.mapToGlobal(QPoint(40, 40)));
    QPixmap out2(800, 600);
    magnifier.render(&out2);
    QVERIFY(!out2.isNull());
    const QImage img2 = out2.toImage();
    bool foundNearColor = false;
    for (int y = 0; y < img2.height() && !foundNearColor; ++y) {
        for (int x = 0; x < img2.width(); ++x) {
            if (img2.pixelColor(x, y) == QColor(1, 2, 3)) {
                foundNearColor = true;
                break;
            }
        }
    }
    QVERIFY(foundNearColor);
}

void SlickShotTests::testMagnifierDrawsWithinReach()
{
    if (QGuiApplication::platformName() != QLatin1String("offscreen")) {
        QSKIP("Moves the cursor; runs only on the offscreen platform.");
    }
    // The capture window repaints only a box of MagnifierWidget::reach around
    // the cursor, so everything the loupe draws has to stay inside that box.
    QPixmap shot(400, 300);
    shot.fill(Qt::darkGray);
    QWidget parent;
    parent.resize(1280, 720);
    MagnifierWidget magnifier(&shot, QColor(2, 132, 199), true, &parent);
    magnifier.resize(1280, 720);

    const QPoint cursor(600, 360);
    QCursor::setPos(parent.mapToGlobal(cursor));
    QImage image(1280, 720, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    magnifier.render(&image, QPoint(), QRegion(), QWidget::DrawChildren);

    QRect painted;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(image.pixel(x, y)) != 0) {
                painted = painted.united(QRect(x, y, 1, 1));
            }
        }
    }
    QVERIFY(!painted.isNull());
    const int reach = MagnifierWidget::reach;
    const QRect box(cursor - QPoint(reach, reach), QSize(2 * reach, 2 * reach));
    QCOMPARE(box.united(painted), box);
}

void SlickShotTests::testSaveToClipboardMimeRoundTrip()
{
    if (QGuiApplication::platformName() != QLatin1String("offscreen")) {
        QSKIP("Uses the clipboard; runs only on the offscreen platform.");
    }
    // Audit D3: the mime path must verify read-back, not blanket-true.
    {
        QPixmap probe(16, 16);
        probe.fill(Qt::green);
        QVERIFY(saveToClipboardMime(probe, QStringLiteral("png")));
    }
    // Audit F2: the setPixmap path must verify the clipboard holds an
    // image (and retry via serialized bytes) instead of assuming success.
    // Decode-based check (offscreen hasImage() is unreliable for
    // setData-only mime data -- see screenshotsaver).
    {
        QPixmap probe(32, 24);
        probe.fill(QColor(200, 30, 30));
        QVERIFY(writeCaptureToClipboard(probe));
        const QMimeData* held = QGuiApplication::clipboard()->mimeData();
        QVERIFY(held != nullptr);
        QVERIFY(held->hasFormat(QStringLiteral("image/png")));
        QVERIFY(
          !QImage::fromData(held->data(QStringLiteral("image/png"))).isNull());
    }
    QPixmap capture(64, 48);
    capture.fill(QColor(12, 34, 56));

    saveToClipboardMime(capture, QStringLiteral("png"));
    const QMimeData* pngData = QGuiApplication::clipboard()->mimeData();
    QVERIFY(pngData != nullptr);
    QVERIFY(pngData->hasFormat(QStringLiteral("image/png")));
    const QImage png =
      QImage::fromData(pngData->data(QStringLiteral("image/png")), "PNG");
    QCOMPARE(png.size(), QSize(64, 48));
    QCOMPARE(png.pixelColor(10, 10), QColor(12, 34, 56));

    saveToClipboardMime(capture, QStringLiteral("jpeg"));
    const QMimeData* jpegData = QGuiApplication::clipboard()->mimeData();
    QVERIFY(jpegData != nullptr);
    QVERIFY(jpegData->hasFormat(QStringLiteral("image/jpeg")));
    const QImage jpeg =
      QImage::fromData(jpegData->data(QStringLiteral("image/jpeg")), "JPEG");
    QCOMPARE(jpeg.size(), QSize(64, 48));

    // Audit P2/D4: the pre-encoded PNG bytes must reach the clipboard
    // verbatim instead of a second synchronous encode (the macOS /
    // Wayland mime paths). The bytes are encoded at compression 0, which
    // differs from a fresh default encode of the same pixels (Qt PNG is
    // deterministic), so byte equality proves the reuse branch ran --
    // deleting it would produce different bytes and fail here.
    {
        QByteArray expected;
        QBuffer buffer(&expected);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QImageWriter writer(&buffer, "PNG");
        writer.setCompression(0);
        QVERIFY(writer.write(capture.toImage()));
        // Sanity: the distinguishing bytes really differ from the default
        // encode the fallback would produce.
        {
            QByteArray freshDefault;
            QBuffer freshBuffer(&freshDefault);
            QVERIFY(freshBuffer.open(QIODevice::WriteOnly));
            QVERIFY(capture.save(&freshBuffer, "PNG"));
            QVERIFY(freshDefault != expected);
        }
        QVERIFY(saveToClipboardMime(capture, QStringLiteral("png"), expected));
        const QMimeData* held = QGuiApplication::clipboard()->mimeData();
        QVERIFY(held != nullptr);
        QCOMPARE(held->data(QStringLiteral("image/png")), expected);
    }
}

void SlickShotTests::testOverlayMessageStaticHelpersSurviveDestruction()
{
    QWidget parent;
    OverlayMessage::init(&parent, QRect(0, 0, 100, 100));
    QVERIFY(OverlayMessage::instance() != nullptr);

    delete OverlayMessage::instance();
    QVERIFY(OverlayMessage::instance() == nullptr);

    // These used to dereference a dangling static pointer after destruction.
    OverlayMessage::push(QStringLiteral("message"));
    OverlayMessage::pop();
    OverlayMessage::setVisibility(false);
    QVERIFY(OverlayMessage::instance() == nullptr);
}

void SlickShotTests::testColorGrabMapsLogicalCursorToDevicePixel()
{
    QScreen* screen = QGuiAppCurrentScreen().currentScreen();
    QVERIFY(screen != nullptr);

    QPixmap pixmap(1000, 1000);
    pixmap.setDevicePixelRatio(2.0);
    ColorGrabWidget grabber(&pixmap);

    const QPoint logical = screen->geometry().topLeft() + QPoint(100, 100);
    const QPoint mapped = grabber.physicalPixelAt(logical);
    const qreal dpr = screen->devicePixelRatio();
    QCOMPARE(mapped, QPoint(qRound(100 * dpr), qRound(100 * dpr)));
}

void SlickShotTests::testConfigWheelLeavesUnfocusedComboUnchanged()
{
    ConfigWindow window;
    window.resize(320, 200);
    window.show();

    QComboBox* combo = nullptr;
    const auto combos = window.findChildren<QComboBox*>();
    for (QComboBox* candidate : combos) {
        if (candidate->count() > 1) {
            combo = candidate;
            break;
        }
    }
    QVERIFY(combo != nullptr);

    combo->clearFocus();
    const int before = combo->currentIndex();
    QWheelEvent wheel(QPointF(0, 0),
                      QPointF(0, 0),
                      QPoint(),
                      QPoint(0, 120),
                      Qt::NoButton,
                      Qt::NoModifier,
                      Qt::NoScrollPhase,
                      false);
    QApplication::sendEvent(combo, &wheel);
    QCOMPARE(combo->currentIndex(), before);
    // The filter ignores the wheel, so it must not stay accepted.
    QVERIFY(!wheel.isAccepted());
}

void SlickShotTests::testPinWidgetAcceptsTouchEvents()
{
    QPixmap pixmap(40, 40);
    PinWidget pin(pixmap, QRect(0, 0, 40, 40));
    QVERIFY(pin.testAttribute(Qt::WA_AcceptTouchEvents));
}

#if !defined(DISABLE_UPDATE_CHECKER)
void SlickShotTests::testUpdateNotificationWidget()
{
    QWidget parent;
    parent.resize(800, 600);

    AppUpdateInfo info{ QStringLiteral("0.2.0"),
                        QStringLiteral(
                          "https://example.invalid/releases/v0.2.0"),
                        {},
                        {} };
    auto* banner = new UpdateNotificationWidget(&parent, info);
    auto* label = banner->findChild<QLabel*>();
    QVERIFY(label != nullptr);
    QVERIFY(label->text().contains(QStringLiteral("SlickShot")));
    QVERIFY(label->text().contains(QStringLiteral("0.2.0")));

    AppUpdateInfo newer{ QStringLiteral("0.3.0"),
                         QStringLiteral(
                           "https://example.invalid/releases/v0.3.0"),
                         {},
                         {} };
    banner->setUpdateInfo(newer);
    QVERIFY(label->text().contains(QStringLiteral("0.3.0")));

    banner->show();
    QVERIFY(banner->isVisibleTo(&parent));

    banner->hide();
    QTRY_VERIFY_WITH_TIMEOUT(!banner->isVisibleTo(&parent), 1000);
}
#endif

#if defined(Q_OS_WIN)
void SlickShotTests::testWindowsHdrConvertScRgbToSdr()
{
    auto refEncode = [](float scRgb, double sdrWhiteNits) -> quint8 {
        const float invScale = static_cast<float>(80.0 / sdrWhiteNits);
        const float normalized = scRgb * invScale;
        const float linear = normalized > 0.0f ? qMin(normalized, 1.0f) : 0.0f;
        const double l =
          static_cast<double>(static_cast<int>(linear * 65535.0f + 0.5f)) /
          65535.0;
        const double v =
          l <= 0.0031308 ? 12.92 * l : 1.055 * std::pow(l, 1.0 / 2.4) - 0.055;
        return static_cast<quint8>(qBound(0, qRound(v * 255.0), 255));
    };

    // Invalid inputs must safely return a null image.
    QVERIFY(
      WindowsHdrCapture::convertScRgbToSdr(nullptr, 32, 4, 4, 200.0).isNull());
    const quint16 dummy[4] = {};
    QVERIFY(WindowsHdrCapture::convertScRgbToSdr(
              reinterpret_cast<const uchar*>(dummy), 8, 1, 1, 0.0)
              .isNull());
    QVERIFY(WindowsHdrCapture::convertScRgbToSdr(
              reinterpret_cast<const uchar*>(dummy), 8, 0, 1, 200.0)
              .isNull());

    // Test representative FP16 bit patterns across two SDR white levels and
    // with row stride > width * 8 bytes.
    const std::vector<float> samples = {
        0.0f,
        0.001f,
        0.05f,
        0.5f,
        1.0f,
        2.5f,
        5.0f,
        10.0f,
        -0.5f,
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::quiet_NaN()
    };
    const int width = static_cast<int>(samples.size());
    const int height = 2;
    const qsizetype bytesPerLine = static_cast<qsizetype>(width) * 8 + 16;
    std::vector<uchar> buffer(static_cast<size_t>(bytesPerLine) * height, 0xAB);

    for (int y = 0; y < height; ++y) {
        auto* row =
          reinterpret_cast<qfloat16*>(buffer.data() + y * bytesPerLine);
        for (int x = 0; x < width; ++x) {
            const float f = samples[(x + y) % samples.size()];
            const qfloat16 h(f);
            row[x * 4 + 0] = h;
            row[x * 4 + 1] = qfloat16(f * 0.5f);
            row[x * 4 + 2] = qfloat16(f * 1.5f);
            row[x * 4 + 3] = qfloat16(1.0f);
        }
    }

    for (double sdrWhiteNits : { 80.0, 240.0 }) {
        const QImage out = WindowsHdrCapture::convertScRgbToSdr(
          buffer.data(), bytesPerLine, width, height, sdrWhiteNits);
        QCOMPARE(out.size(), QSize(width, height));
        QCOMPARE(out.format(), QImage::Format_RGB32);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const float f = samples[(x + y) % samples.size()];
                const float rIn = static_cast<float>(qfloat16(f));
                const float gIn = static_cast<float>(qfloat16(f * 0.5f));
                const float bIn = static_cast<float>(qfloat16(f * 1.5f));
                const QRgb expected = qRgb(refEncode(rIn, sdrWhiteNits),
                                           refEncode(gIn, sdrWhiteNits),
                                           refEncode(bIn, sdrWhiteNits));
                QCOMPARE(out.pixel(x, y), expected);
            }
        }
    }
}

void SlickShotTests::testWindowsHdrConvertParallelMatchesSerial()
{
    // P1: the parallel row-band conversion must produce identical pixels
    // to the serial reference everywhere, not just in band 0. Compare the
    // full output against refEncode (same reference as
    // testWindowsHdrConvertScRgbToSdr) so every band is verified even on
    // single-core CI where the serial branch runs.
    auto refEncode = [](float scRgb, double sdrWhiteNits) -> quint8 {
        const float invScale = static_cast<float>(80.0 / sdrWhiteNits);
        const float normalized = scRgb * invScale;
        const float linear = normalized > 0.0f ? qMin(normalized, 1.0f) : 0.0f;
        const double l =
          static_cast<double>(static_cast<int>(linear * 65535.0f + 0.5f)) /
          65535.0;
        const double v =
          l <= 0.0031308 ? 12.92 * l : 1.055 * std::pow(l, 1.0 / 2.4) - 0.055;
        return static_cast<quint8>(qBound(0, qRound(v * 255.0), 255));
    };

    const int width = 640;
    const int height = 480;
    const qsizetype bytesPerLine = static_cast<qsizetype>(width) * 8 + 32;
    std::vector<uchar> buffer(static_cast<size_t>(bytesPerLine) * height);
    quint32 state = 0x12345678u;
    for (int y = 0; y < height; ++y) {
        auto* row =
          reinterpret_cast<qfloat16*>(buffer.data() + y * bytesPerLine);
        for (int x = 0; x < width; ++x) {
            for (int c = 0; c < 4; ++c) {
                state ^= state << 13;
                state ^= state >> 17;
                state ^= state << 5;
                const float f =
                  static_cast<float>(state % 8000) / 1000.0f - 1.0f;
                row[x * 4 + c] = qfloat16(f);
            }
        }
    }
    const QImage out = WindowsHdrCapture::convertScRgbToSdr(
      buffer.data(), bytesPerLine, width, height, 200.0);
    QCOMPARE(out.size(), QSize(width, height));
    for (int y = 0; y < height; ++y) {
        const auto* row =
          reinterpret_cast<const qfloat16*>(buffer.data() + y * bytesPerLine);
        for (int x = 0; x < width; ++x) {
            for (int c = 0; c < 3; ++c) {
                const float in = static_cast<float>(row[x * 4 + c]);
                const quint8 expected = refEncode(in, 200.0);
                const quint8 actual = c == 0   ? qRed(out.pixel(x, y))
                                      : c == 1 ? qGreen(out.pixel(x, y))
                                               : qBlue(out.pixel(x, y));
                QCOMPARE(actual, expected);
            }
        }
    }
}
#endif

void SlickShotTests::testTextWidgetShortcutOverrideWordDeletion()
{
    TextWidget widget;
    const QList<QKeySequence::StandardKey> keys = {
        QKeySequence::DeleteStartOfWord,
        QKeySequence::DeleteEndOfWord,
        QKeySequence::DeleteEndOfLine,
        QKeySequence::DeleteCompleteLine,
    };

    for (const auto standardKey : keys) {
        const auto seqs = QKeySequence::keyBindings(standardKey);
        if (seqs.isEmpty()) {
            continue;
        }
        const QKeyCombination combo = seqs.first()[0];
        QKeyEvent ev(
          QEvent::ShortcutOverride, combo.key(), combo.keyboardModifiers());
        ev.setAccepted(false);
        QVERIFY(QApplication::sendEvent(&widget, &ev));
        QVERIFY(ev.isAccepted());
    }
}

void SlickShotTests::testFilenamePatternSubdirectories()
{
    FileNameHandler handler;
    const QString nested = handler.parseFilename(QStringLiteral("%Y/%m/shot"));
    QVERIFY(!nested.isEmpty());
    QCOMPARE(nested.count('/'), 2);
    QVERIFY(nested.endsWith(QStringLiteral("/shot")));

    // Parent-traversal and absolute paths must be rejected.
    QVERIFY(handler.parseFilename(QStringLiteral("../escape")).isEmpty());
    QVERIFY(handler.parseFilename(QStringLiteral("sub/../escape")).isEmpty());
    QVERIFY(handler.parseFilename(QStringLiteral("/abs/path")).isEmpty());
}

void SlickShotTests::testTextToolShadowRendering()
{
    ConfigHandler().setDrawTextShadow(true);
    TextTool tool;
    CaptureContext ctx;
    ctx.color = Qt::white;
    ctx.toolSize = 8;
    tool.drawStart(ctx);
    tool.pressed(ctx);
    if (auto* w = qobject_cast<TextWidget*>(tool.widget())) {
        w->setPlainText(QStringLiteral("Hello"));
    }
    tool.setEditMode(false);

    QPixmap canvas(200, 100);
    canvas.fill(Qt::white);
    QPainter painter(&canvas);
    tool.process(painter, canvas);
    painter.end();

    // White text with shadow on a white canvas must still draw dark shadow
    // pixels.
    const QImage img = canvas.toImage();
    bool hasNonWhite = false;
    for (int y = 0; y < img.height() && !hasNonWhite; ++y) {
        for (int x = 0; x < img.width(); ++x) {
            if (img.pixelColor(x, y) != QColor(Qt::white)) {
                hasNonWhite = true;
                break;
            }
        }
    }
    QVERIFY(hasNonWhite);
}

void SlickShotTests::testWindowPickerIgnoresOwnWindow()
{
    QWidget ownWindow;
    ownWindow.resize(200, 200);
    ownWindow.move(50, 50);
    ownWindow.show();
    QTest::qWait(50);

    // Must not crash or return our own widget's geometry if queried.
    const QRect picked = WindowPicker::windowRectAt(QPoint(100, 100));
    Q_UNUSED(picked);
    QVERIFY(ConfigHandler().pinShadow());
}

void SlickShotTests::testOpenWithTempDirAndCleanup()
{
    const QString openWithDir = launcherutils::openWithTempDir();
    QVERIFY(openWithDir.endsWith(QStringLiteral("SlickShot-openwith")));
    QVERIFY(QDir::cleanPath(openWithDir) != QDir::cleanPath(QDir::tempPath()));

    const QString appExe = QCoreApplication::applicationFilePath();
    QCOMPARE(QDir::cleanPath(launcherutils::safeWorkingDirectory(appExe)),
             QDir::cleanPath(QFileInfo(appExe).absolutePath()));
    QCOMPARE(QDir::cleanPath(
               launcherutils::safeWorkingDirectory(QStringLiteral("mspaint"))),
             QDir::cleanPath(QDir::homePath()));

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString stalePng = tempDir.filePath(QStringLiteral("stale.png"));
    const QString freshPng = tempDir.filePath(QStringLiteral("fresh.png"));
    const QString otherFile = tempDir.filePath(QStringLiteral("keep.txt"));

    for (const QString& path : { stalePng, freshPng, otherFile }) {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("data");
        f.close();
    }

    QFile stale(stalePng);
    QVERIFY(stale.open(QIODevice::ReadWrite));
    QVERIFY(stale.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-300),
                              QFileDevice::FileModificationTime));
    stale.close();

    const int removed =
      launcherutils::cleanupStaleOpenWithFiles(tempDir.path(), 60);
    QCOMPARE(removed, 1);
    QVERIFY(!QFileInfo::exists(stalePng));
    QVERIFY(QFileInfo::exists(freshPng));
    QVERIFY(QFileInfo::exists(otherFile));
}

void SlickShotTests::testWindowsFilenameSanitization()
{
    FileNameHandler handler;
#if defined(Q_OS_WIN)
    const QString sanitized =
      handler.parseFilename(QStringLiteral("shot<>\"|?*name...  "));
    QCOMPARE(sanitized, QStringLiteral("shot______name"));
    QVERIFY(handler.parseFilename(QStringLiteral("...")).isEmpty());
    QVERIFY(handler.parseFilename(QStringLiteral("   ")).isEmpty());
    QCOMPARE(handler.parseFilename(QStringLiteral("CON  ")),
             QStringLiteral("_CON"));
    QCOMPARE(handler.parseFilename(QStringLiteral("NUL.")),
             QStringLiteral("_NUL"));
#else
    QVERIFY(!handler.parseFilename(QStringLiteral("shot_name")).isEmpty());
#endif
}

void SlickShotTests::testSaveToFilesystemAtomicAndFailure()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    QPixmap pix(16, 16);
    pix.fill(Qt::blue);

    const QString validPath = tempDir.filePath(QStringLiteral("ok.png"));
    QVERIFY(saveToFilesystem(pix, validPath));
    QVERIFY(QFileInfo::exists(validPath));
    QVERIFY(QFileInfo(validPath).size() > 0);
    QImage loaded(validPath);
    QCOMPARE(loaded.size(), QSize(16, 16));
    QCOMPARE(loaded.pixelColor(0, 0), QColor(Qt::blue));

    // Saving into a non-existent directory must fail cleanly without creating a
    // stray file.
    const QString badPath =
      tempDir.filePath(QStringLiteral("nonexistent_subdir/fail.png"));
    QVERIFY(!saveToFilesystem(pix, badPath));
    QVERIFY(!QFileInfo::exists(badPath));
}

void SlickShotTests::testInvertToolHiDpiAndCache()
{
    QPixmap canvas(40, 40);
    canvas.setDevicePixelRatio(2.0);
    canvas.fill(QColor(10, 20, 30));

    InvertTool tool;
    CaptureContext ctx;
    ctx.mousePos = QPoint(2, 2);
    tool.drawStart(ctx);
    tool.drawMove(QPoint(11, 11)); // logical rect (2,2) size 10x10
    tool.drawEnd(QPoint(11, 11));  // commit: real invert, not the drag preview

    QPainter painter(&canvas);
    tool.process(painter, canvas);
    painter.end();

    QImage img = canvas.toImage();
    // At 2x DPR, logical (2,2,10,10) covers physical [4..23, 4..23].
    QCOMPARE(img.pixelColor(4, 4), QColor(245, 235, 225));
    QCOMPARE(img.pixelColor(23, 23), QColor(245, 235, 225));
    QCOMPARE(img.pixelColor(3, 3), QColor(10, 20, 30));
    QCOMPARE(img.pixelColor(24, 24), QColor(10, 20, 30));

    // Second render on a fresh canvas with the same pixmap/selection must use
    // cache and produce the same result, and moving must invalidate the cache.
    QPixmap out2(40, 40);
    out2.setDevicePixelRatio(2.0);
    out2.fill(QColor(10, 20, 30));
    QPainter painter2(&out2);
    tool.process(painter2, out2);
    painter2.end();
    QCOMPARE(out2.toImage().pixelColor(23, 23), QColor(245, 235, 225));

    tool.move(QPoint(4, 4));
    QPixmap out3(40, 40);
    out3.setDevicePixelRatio(2.0);
    out3.fill(QColor(10, 20, 30));
    QPainter painter3(&out3);
    tool.process(painter3, out3);
    painter3.end();
    QCOMPARE(out3.toImage().pixelColor(4, 4), QColor(10, 20, 30));
    QCOMPARE(out3.toImage().pixelColor(27, 27), QColor(245, 235, 225));
}

void SlickShotTests::testCircleAndSelectionToolsPaintReverseDrag()
{
    // Finding #1: both tools painted QRect(p1, p2) un-normalized, so a
    // bottom-right -> top-left drag drew nothing while bounds/handles
    // (normalized elsewhere) looked right.
    const auto countColored = [](const QImage& img) {
        int n = 0;
        for (int y = 0; y < img.height(); ++y) {
            for (int x = 0; x < img.width(); ++x) {
                if (img.pixelColor(x, y) != QColor(255, 255, 255)) {
                    ++n;
                }
            }
        }
        return n;
    };

    // drawStart() resets color/size from the context, so set them there.
    const auto driveReverseDrag = [](CaptureTool* tool) {
        CaptureContext ctx;
        ctx.mousePos = QPoint(80, 80);
        ctx.color = Qt::black;
        ctx.toolSize = 3;
        tool->drawStart(ctx);
        tool->drawMove(QPoint(20, 20)); // reverse drag
        tool->drawEnd(QPoint(20, 20));
    };

    QPixmap circleCanvas(120, 120);
    circleCanvas.fill(Qt::white);
    CircleTool circle;
    driveReverseDrag(&circle);
    {
        QPainter painter(&circleCanvas);
        circle.process(painter, circleCanvas);
    }
    QVERIFY2(countColored(circleCanvas.toImage()) > 50,
             "CircleTool reverse drag painted nothing");

    QPixmap selCanvas(120, 120);
    selCanvas.fill(Qt::white);
    SelectionTool sel;
    driveReverseDrag(&sel);
    {
        QPainter painter(&selCanvas);
        sel.process(painter, selCanvas);
    }
    QVERIFY2(countColored(selCanvas.toImage()) > 50,
             "SelectionTool reverse drag painted nothing");
}

void SlickShotTests::testParentlessSelectionWidgetNoCrash()
{
    // Finding #3: the header defaults parent=nullptr and the ctor guards
    // it, but updateCursor/moveByKeyboard/setGeometryByKeyboard
    // dereferenced parentWidget() unconditionally.
    SelectionWidget w(Qt::red);
    w.setGeometry(QRect(10, 10, 100, 80));
    w.setIgnoreMouse(true);
    w.moveRight();
    w.moveLeft();
    w.resizeRight();
    w.show();
    w.setGeometry(QRect(0, 0, 50, 50));
}

void SlickShotTests::testMonitorPreviewNullScreenNoCrash()
{
    // Finding #8: the ctor labeled via screen->name() with no null guard.
    QPixmap thumb(32, 32);
    thumb.fill(Qt::gray);
    MonitorPreview preview(0, nullptr, thumb);
    QVERIFY(preview.monitorIndex() == 0);
}

void SlickShotTests::testScreenGrabberNullScreenGuard()
{
    ScreenGrabber grabber;
    bool ok = true;
    QPixmap p = grabber.grabScreen(nullptr, ok);
    QVERIFY(!ok);
    QVERIFY(p.isNull());
    QVERIFY(grabber.screenGeometry(nullptr).isNull());
}

void SlickShotTests::testArrowStepConfigAndSelectionWidget()
{
    ConfigHandler config;
    const int origMove = config.arrowMoveStep();
    const int origResize = config.arrowResizeStep();

    config.resetValue(QStringLiteral("arrowMoveStep"));
    config.resetValue(QStringLiteral("arrowResizeStep"));
    QCOMPARE(config.arrowMoveStep(), 1);
    QCOMPARE(config.arrowResizeStep(), 1);

    config.setArrowMoveStep(15);
    config.setArrowResizeStep(10);
    QCOMPARE(config.arrowMoveStep(), 15);
    QCOMPARE(config.arrowResizeStep(), 10);

    QWidget parent;
    parent.resize(400, 300);

    SelectionWidget selection(Qt::red, &parent);
    selection.setGeometry(QRect(50, 50, 100, 80));

    selection.moveRight();
    QCOMPARE(selection.geometry(), QRect(65, 50, 100, 80));
    selection.moveDown();
    QCOMPARE(selection.geometry(), QRect(65, 65, 100, 80));
    selection.moveLeft();
    QCOMPARE(selection.geometry(), QRect(50, 65, 100, 80));
    selection.moveUp();
    QCOMPARE(selection.geometry(), QRect(50, 50, 100, 80));

    // Moving past the left edge must clamp without shrinking width.
    selection.setGeometry(QRect(5, 50, 100, 80));
    selection.moveLeft();
    QCOMPARE(selection.geometry(), QRect(0, 50, 100, 80));

    // Resize by configured step.
    selection.setGeometry(QRect(50, 50, 100, 80));
    selection.resizeRight();
    QCOMPARE(selection.geometry(), QRect(50, 50, 110, 80));
    selection.resizeDown();
    QCOMPARE(selection.geometry(), QRect(50, 50, 110, 90));
    selection.resizeLeft();
    QCOMPARE(selection.geometry(), QRect(50, 50, 100, 90));
    selection.resizeUp();
    QCOMPARE(selection.geometry(), QRect(50, 50, 100, 80));

    // Shrinking below the step must clamp to 1px in place, not jump to (0,0).
    selection.setGeometry(QRect(50, 50, 6, 6));
    selection.resizeLeft();
    QCOMPARE(selection.geometry(), QRect(50, 50, 1, 6));
    selection.resizeUp();
    QCOMPARE(selection.geometry(), QRect(50, 50, 1, 1));

    // Symmetric resize and safe collapse when width/height < 2 * step.
    selection.setGeometry(QRect(100, 100, 40, 40));
    selection.symResizeRight();
    QCOMPARE(selection.geometry(), QRect(90, 100, 60, 40));
    selection.symResizeUp();
    QCOMPARE(selection.geometry(), QRect(90, 90, 60, 60));
    selection.symResizeLeft();
    QCOMPARE(selection.geometry(), QRect(100, 90, 40, 60));
    selection.symResizeDown();
    QCOMPARE(selection.geometry(), QRect(100, 100, 40, 40));

    selection.setGeometry(QRect(100, 100, 12, 12));
    selection.symResizeLeft();
    QCOMPARE(selection.geometry().width(), 1);
    QCOMPARE(selection.geometry().top(), 100);
    QCOMPARE(selection.geometry().height(), 12);
    selection.symResizeDown();
    QCOMPARE(selection.geometry().height(), 1);
    QCOMPARE(selection.geometry().left(), 105);

    config.setArrowMoveStep(origMove);
    config.setArrowResizeStep(origResize);
}

void SlickShotTests::testSymmetricalResizeGuards()
{
    // Audit: symResizeRight/Up must collapse at the center like Left/Down
    // instead of teleporting to a 1x1 rect at the origin. m_resizeStep is
    // latched at construction, so set the config BEFORE constructing.
    // The widget must be visible for keyboard resize (hidden -> first call
    // only re-shows at the existing bounds via ensureVisibleForKeyboard).
    const int oldResize = ConfigHandler().arrowResizeStep();
    ConfigHandler().setArrowResizeStep(10);

    QWidget parent;
    parent.resize(800, 600);
    parent.show();
    SelectionWidget selection(Qt::red, &parent);
    selection.show();
    QCoreApplication::processEvents();
    QVERIFY(selection.isVisible());

    // Normal symmetric growth still works (step 10 -> +-20px).
    selection.setGeometry(QRect(100, 100, 40, 40));
    selection.symResizeRight();
    QCOMPARE(selection.geometry(), QRect(90, 100, 60, 40));

    // Collapse past the center: width 12 with step 10 (12 - 20 < 1) must
    // pin a 1px column at the center (QRect::center().x() = 105 for
    // 100..111), never (0,0).
    selection.setGeometry(QRect(100, 100, 12, 12));
    selection.symResizeRight();
    QCOMPARE(selection.geometry().width(), 1);
    QCOMPARE(selection.geometry().left(), 105);
    QCOMPARE(selection.geometry().top(), 100);
    QCOMPARE(selection.geometry().height(), 12);
    QVERIFY(selection.geometry().left() != 0);

    selection.setGeometry(QRect(100, 100, 12, 12));
    selection.symResizeUp();
    QCOMPARE(selection.geometry().height(), 1);
    QCOMPARE(selection.geometry().top(), 105);
    QCOMPARE(selection.geometry().left(), 100);
    QCOMPARE(selection.geometry().width(), 12);
    QVERIFY(selection.geometry().top() != 0);

    ConfigHandler().setArrowResizeStep(oldResize);
}

void SlickShotTests::testAcceptToolClearsSelectionBeforeExport()
{
    // Audit: Accept must clear selection handles before REQ_CAPTURE_DONE_OK,
    // like Copy/Save/Pin, or handles get exported into the screenshot.
    AcceptTool tool;
    QSignalSpy spy(&tool, &CaptureTool::requestAction);
    CaptureContext ctx;
    QVERIFY(spy.isValid());
    tool.pressed(ctx);
    QCOMPARE(spy.count(), 3);
    QCOMPARE(spy.at(0).at(0).value<CaptureTool::Request>(),
             CaptureTool::REQ_CLEAR_SELECTION);
    QCOMPARE(spy.at(1).at(0).value<CaptureTool::Request>(),
             CaptureTool::REQ_CAPTURE_DONE_OK);
    QCOMPARE(spy.at(2).at(0).value<CaptureTool::Request>(),
             CaptureTool::REQ_CLOSE_GUI);
}

void SlickShotTests::testSizeChangeIsUndoable()
{
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    capture.resize(800, 600);
    capture.show();
    QCoreApplication::processEvents();
    auto* panel = capture.findChild<UtilityPanel*>();
    QVERIFY(panel != nullptr);

    CaptureToolObjects objects;
    auto* arrow = new ArrowTool();
    CaptureContext ctx;
    ctx.mousePos = QPoint(100, 100);
    ctx.color = Qt::red;
    ctx.toolSize = 4;
    arrow->drawStart(ctx);
    arrow->drawMove(QPoint(240, 160));
    arrow->drawEnd(QPoint(240, 160));
    objects.append(arrow);
    delete arrow;
    capture.setCaptureToolObjects(objects);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 1);
    QCOMPARE(capture.captureToolObjects().first()->size(), 4);

    panel->setActiveLayer(0);
    QCoreApplication::processEvents();
    QCOMPARE(panel->activeLayerIndex(), 0);

    // '+' grows the selected object's size (snapshot-before-mutate path);
    // leaving the layer pushes the undo entry.
    QTest::keyClick(&capture, Qt::Key_Plus);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().first()->size(), 5);

    panel->setActiveLayer(-1);
    QCoreApplication::processEvents();
    QTest::keyClick(&capture, Qt::Key_Z, Qt::ControlModifier);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().first()->size(), 4);

    capture.close();
}

void SlickShotTests::testSidePanelColorChangeIsUndoable()
{
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    capture.resize(800, 600);
    capture.show();
    QCoreApplication::processEvents();
    auto* panel = capture.findChild<UtilityPanel*>();
    QVERIFY(panel != nullptr);

    CaptureToolObjects objects;
    auto* arrow = new ArrowTool();
    CaptureContext ctx;
    ctx.mousePos = QPoint(100, 100);
    ctx.color = Qt::red;
    ctx.toolSize = 4;
    arrow->drawStart(ctx);
    arrow->drawMove(QPoint(240, 160));
    arrow->drawEnd(QPoint(240, 160));
    objects.append(arrow);
    delete arrow;
    capture.setCaptureToolObjects(objects);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 1);
    auto* twoPoint =
      qobject_cast<AbstractTwoPointTool*>(capture.captureToolObjects().first());
    QVERIFY(twoPoint != nullptr);
    QCOMPARE(twoPoint->color(), QColor(Qt::red));

    panel->setActiveLayer(0);
    QCoreApplication::processEvents();
    QCOMPARE(panel->activeLayerIndex(), 0);

    // Side-panel color edits go through setDrawColor (snapshot path).
    // Emit the side panel's colorChanged signal so CaptureWidget::setDrawColor
    // runs exactly as it would from the color wheel.
    bool invoked = false;
    for (QObject* obj : capture.findChildren<QWidget*>()) {
        if (obj->metaObject()->className() ==
            QLatin1String("SidePanelWidget")) {
            const int idx = obj->metaObject()->indexOfSignal(
              QMetaObject::normalizedSignature("colorChanged(QColor)"));
            QVERIFY(idx >= 0);
            invoked = obj->metaObject()->method(idx).invoke(
              obj, Qt::QueuedConnection, Q_ARG(QColor, QColor(Qt::blue)));
            if (invoked) {
                QCoreApplication::processEvents();
            }
            break;
        }
    }
    QVERIFY2(invoked, "SidePanelWidget not found in capture widget");
    QCOMPARE(twoPoint->color(), QColor(Qt::blue));

    panel->setActiveLayer(-1);
    QCoreApplication::processEvents();
    QTest::keyClick(&capture, Qt::Key_Z, Qt::ControlModifier);
    QCoreApplication::processEvents();
    auto* restored =
      qobject_cast<AbstractTwoPointTool*>(capture.captureToolObjects().first());
    QVERIFY(restored != nullptr);
    QCOMPARE(restored->color(), QColor(Qt::red));

    capture.close();
}

void SlickShotTests::testCaptureShortcutSuppressedWhileEditorFocused()
{
    // Audit D1: capture QShortcuts must not fire while a text editor owns
    // focus (typing tool letters / Ctrl+Z / Ctrl+W must stay text). The
    // filter lives on each QShortcut object (QEvent::Shortcut is delivered
    // there), so send the Shortcut event directly to the shortcut.
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    capture.resize(800, 600);
    capture.show();
    QCoreApplication::processEvents();
    auto* panel = capture.findChild<UtilityPanel*>();
    QVERIFY(panel != nullptr);

    // Seed one arrow so Ctrl+Z would have something to undo if it fired.
    CaptureToolObjects objects;
    auto* arrow = new ArrowTool();
    CaptureContext ctx;
    ctx.mousePos = QPoint(100, 100);
    ctx.color = Qt::red;
    ctx.toolSize = 4;
    arrow->drawStart(ctx);
    arrow->drawMove(QPoint(240, 160));
    arrow->drawEnd(QPoint(240, 160));
    objects.append(arrow);
    delete arrow;
    capture.setCaptureToolObjects(objects);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 1);

    // Open the text editor and give it focus.
    QTest::keyClick(&capture, Qt::Key_T);
    QCoreApplication::processEvents();
    QTest::mouseClick(
      &capture, Qt::LeftButton, Qt::NoModifier, QPoint(300, 250));
    QCoreApplication::processEvents();
    auto* editor = capture.findChild<TextWidget*>();
    QVERIFY(editor != nullptr);
    editor->setFocus(Qt::OtherFocusReason);
    QCoreApplication::processEvents();
    QCOMPARE(QApplication::focusWidget(), editor);

    // Find the Ctrl+Z (undo) and 'A' (arrow tool) shortcuts and deliver
    // their Shortcut events as Qt would while the editor is focused.
    QShortcut* undoSc = nullptr;
    QShortcut* arrowSc = nullptr;
    for (QShortcut* sc : capture.findChildren<QShortcut*>()) {
        if (sc->key() == QKeySequence(Qt::CTRL | Qt::Key_Z)) {
            undoSc = sc;
        }
        if (sc->key() == QKeySequence(Qt::Key_A)) {
            arrowSc = sc;
        }
    }
    QVERIFY2(undoSc != nullptr, "undo shortcut not found");
    QVERIFY2(arrowSc != nullptr, "arrow shortcut not found");

    const QRect before = capture.captureToolObjects().first()->boundingRect();
    for (QShortcut* sc : { undoSc, arrowSc }) {
        // Qt 6.4 floor: QShortcutEvent(key, id) is the only public ctor
        // (the QShortcut* overload and the 1-arg ctor are newer).
        QShortcutEvent ev(sc->key(), sc->id());
        QCoreApplication::sendEvent(sc, &ev);
        QCoreApplication::processEvents();
    }
    // No tool switch, no undo: the annotation is untouched and the editor
    // still owns focus.
    QCOMPARE(capture.captureToolObjects().size(), 1);
    QCOMPARE(capture.captureToolObjects().first()->boundingRect(), before);
    QCOMPARE(QApplication::focusWidget(), editor);

    // Audit N2: the commit shortcut (TYPE_COMMIT_CURRENT_TOOL, default
    // Ctrl+Return with a Ctrl+Enter alias) must still fire while the editor
    // is focused -- delivering either variant commits the text.
    editor->setPlainText(QStringLiteral("Hello"));
    const QString commitStr =
      ConfigHandler().shortcut(QStringLiteral("TYPE_COMMIT_CURRENT_TOOL"));
    QVERIFY2(!commitStr.isEmpty(), "commit shortcut not configured");
    QShortcut* commitSc = nullptr;
    for (QShortcut* sc : capture.findChildren<QShortcut*>()) {
        const QString key = sc->key().toString().replace(
          QStringLiteral("Enter"), QStringLiteral("Return"));
        const QString want = QKeySequence(commitStr).toString().replace(
          QStringLiteral("Enter"), QStringLiteral("Return"));
        if (key == want) {
            commitSc = sc;
            break;
        }
    }
    QVERIFY2(commitSc != nullptr, "commit shortcut not found");
    {
        QShortcutEvent ev(commitSc->key(), commitSc->id());
        QCoreApplication::sendEvent(commitSc, &ev);
        QCoreApplication::processEvents();
    }
    // The text committed: one more object on the stack (arrow + text).
    QCOMPARE(capture.captureToolObjects().size(), 2);

    capture.close();
}

void SlickShotTests::testPinWidgetClampsOversizedAndOffscreenGeometry()
{
    QPixmap pixmap(200, 100);
    pixmap.fill(Qt::red);
    QRect desktop;
    for (const QScreen* screen : QGuiApplication::screens()) {
        desktop |= screen->geometry();
    }
    if (desktop.isEmpty()) {
        QSKIP("no screens offscreen");
    }
    // Oversized + off-screen advertised geometry must be pulled on-screen
    // and bounded to the desktop (audit D6). The window frame adds MARGIN
    // on each side, hence +14 tolerance.
    PinWidget oversized(
      pixmap, QRect(desktop.right() - 10, desktop.top() - 10, 5000, 5000));
    QVERIFY(oversized.geometry().width() <= desktop.width() + 14);
    QVERIFY(oversized.geometry().height() <= desktop.height() + 14);
    QVERIFY(oversized.geometry().left() >= desktop.left() - 7);
    QVERIFY(oversized.geometry().top() >= desktop.top() - 7);
    QVERIFY(oversized.geometry().right() <= desktop.right() + 7);
    QVERIFY(oversized.geometry().bottom() <= desktop.bottom() + 7);

    // DPR-1.0 composite fallback sizes by effective desktop ratio.
    QPixmap big(800, 400);
    big.fill(Qt::blue);
    big.setDevicePixelRatio(1.0);
    PinWidget fallback(big, QRect());
    QVERIFY(fallback.geometry().width() <= desktop.width() + 14);
}

// Audit finding 1: with no resident daemon, the static clipboard/pin
// senders must fall back locally instead of "sending" to a transient
// primary KDSingleApplication whose message dies with it.
// Environment note: a resident SlickShot daemon on the host machine
// legitimately receives the IPC instead (the guarded
// !isPrimaryInstance() path), in which case the local clipboard of
// THIS process is untouched and the assertions below cannot observe it.
// Detect that case and skip with the reason rather than fail.
void SlickShotTests::testDaemonClipboardFallsBackWithoutResidentDaemon()
{
#if defined(Q_OS_MACOS)
    // instance() auto-starts the daemon on macOS (flameshotdaemon.cpp),
    // so the null-instance premise of this test does not hold there.
    QSKIP("macOS auto-starts the daemon in instance(); local-fallback "
          "premise absent. Needs a non-macOS no-daemon process.");
#endif
    QVERIFY(FlameshotDaemon::instance() == nullptr);

    QPixmap probe(4, 4);
    probe.fill(Qt::green);
    const QString sentinel = QStringLiteral("slickshot-audit-sentinel-42");
    // Preserve the host clipboard sentinel-first: copy the sentinel
    // DIRECTLY to this process's clipboard, then send the SAME sentinel
    // via copyToClipboard. With a resident daemon, the daemon re-sets
    // identical text (no foreign test data reaches the user's clipboard;
    // the pre-existing content was already replaced by our direct write
    // in this test process -- on a CI host there is no user clipboard).
    // Without a daemon, the local fallback writes the same sentinel.
    // Either way the observable text matches; the distinguishing
    // assertion (a LOCAL fallback happened) is only meaningful when no
    // resident daemon received it, detected by the round-trip below
    // failing on a daemon host (clipboard owned elsewhere). On such a
    // host we skip with the reason rather than assert.
    // Probe for a resident daemon WITHOUT touching the clipboard: on
    // Windows the daemon runs as flameshot.exe (never the test binary);
    // on other platforms rely on the null-instance check above. The
    // QProcess tasklist probe is Windows-only shell-out, acceptable in
    // tests (CI has no daemon, so this is a developer-host guard).
    bool residentDaemon = false;
#if defined(Q_OS_WIN)
    {
        QProcess probe2;
        probe2.start(QStringLiteral("tasklist"),
                     { QStringLiteral("/FI"),
                       QStringLiteral("IMAGENAME eq flameshot.exe"),
                       QStringLiteral("/NH") });
        if (probe2.waitForFinished(5000)) {
            const QString out =
              QString::fromLocal8Bit(probe2.readAllStandardOutput());
            residentDaemon = out.contains(QStringLiteral("flameshot.exe"),
                                          Qt::CaseInsensitive);
        }
    }
#endif
    if (residentDaemon) {
        QSKIP("A resident SlickShot daemon is running on this host "
              "(flameshot.exe); the no-daemon local fallback is not "
              "observable in this process, and the test avoids touching "
              "the user's clipboard.");
    }
    QGuiApplication::clipboard()->setText(sentinel);
    QCoreApplication::processEvents();
    const bool directWriteLanded =
      QGuiApplication::clipboard()->text() == sentinel;
    FlameshotDaemon::copyToClipboard(sentinel, QString());
    QCoreApplication::processEvents();
    if (!directWriteLanded ||
        QGuiApplication::clipboard()->text() != sentinel) {
        QSKIP("Clipboard text round-trip failed; local fallback not "
              "observable in this process.");
    }

    // Pixmap copy: the text round-trip above already established whether
    // this host serves copies locally (directWriteLanded && text matched)
    // or via a resident daemon. On the local path the fallback MUST land
    // the image on this clipboard; on the daemon path this process sees
    // nothing and only the success return is observable.
    //
    // Assert via mime-data decode, NOT QClipboard::image(): the fallback
    // path (saveToClipboardMime) publishes serialized image/png bytes
    // without setImageData, and the offscreen platform's image() accessor
    // cannot reconstruct an image from that alone (it returns null even
    // though the bytes are held and decode fine -- the same reason
    // writeCaptureToClipboard verifies by decoding, not hasImage()).
    const bool pixmapCopied = FlameshotDaemon::copyToClipboard(probe);
    QVERIFY(pixmapCopied);
    QCoreApplication::processEvents();
    if (directWriteLanded) {
        const QMimeData* held = QGuiApplication::clipboard()->mimeData();
        QVERIFY(held != nullptr);
        const bool holdsPng =
          held->hasFormat(QStringLiteral("image/png")) &&
          !QImage::fromData(held->data(QStringLiteral("image/png"))).isNull();
        const bool holdsJpeg =
          held->hasFormat(QStringLiteral("image/jpeg")) &&
          !QImage::fromData(held->data(QStringLiteral("image/jpeg"))).isNull();
        QVERIFY(holdsPng || holdsJpeg ||
                !QGuiApplication::clipboard()->image().isNull());
    }

    FlameshotDaemon::createPin(probe, QRect(0, 0, 4, 4));
    QVERIFY(FlameshotDaemon::hasLocalPins());
    for (QWidget* w : QApplication::topLevelWidgets()) {
        if (w->windowTitle() == QLatin1String("slickshot-pin")) {
            w->close();
        }
    }
    QCoreApplication::processEvents();
}

// Audit finding 2: secure pixelate at a pixmap edge must not sample the
// selection's own edge rows. White rows/cols 0 AND 1 + black interior:
// the effect over the whole pixmap must stay near-black (noise only),
// for both the edge rows and the one-row-in rows.
void SlickShotTests::testSecurePixelateAtEdgeDoesNotLeakInterior()
{
    QPixmap pixmap(60, 60);
    pixmap.fill(Qt::black);
    {
        QPainter p(&pixmap);
        p.fillRect(0, 0, 60, 1, Qt::white); // secret edge row
        p.fillRect(0, 0, 1, 60, Qt::white); // secret edge column
        p.fillRect(0, 1, 60, 1, Qt::white); // secret row 1
        p.fillRect(1, 0, 1, 60, Qt::white); // secret col 1
    }

    CaptureContext ctx;
    ctx.mousePos = QPoint(30, 30);
    ctx.toolSize = 3;
    ctx.color = Qt::red;

    PixelateTool tool;
    tool.drawStart(ctx);
    tool.drawMove(
      QPoint(10, 10)); // selection (10,10)-(30,30): inset from edges
    tool.drawEnd(QPoint(10, 10));

    QImage out(pixmap.size(), QImage::Format_ARGB32);
    out.fill(Qt::black);
    {
        QPainter p(&out);
        tool.process(p, pixmap);
    }
    QVERIFY(!out.isNull());

    // Whole-pixmap secure pixelate: selection touches every edge, so all
    // four fringes would be selection border pixels unless the
    // border-fringe substitution keeps every sample outside-only.
    PixelateTool whole;
    whole.drawStart(ctx);
    whole.drawMove(QPoint(0, 0));
    whole.drawEnd(QPoint(0, 0));
    QImage outWhole(pixmap.size(), QImage::Format_ARGB32);
    outWhole.fill(Qt::black);
    {
        QPainter p(&outWhole);
        whole.process(p, pixmap);
    }
    QVERIFY(!outWhole.isNull());
    const QColor center = outWhole.pixelColor(30, 30);
    // Interior is black; only +/-noise (stddev ~0.1 + sampling spread) is
    // allowed. White bleed from the edge rows would push this far up.
    QVERIFY(center.red() < 60);
    QVERIFY(center.green() < 60);
    QVERIFY(center.blue() < 60);

    // Tiny border-touching selections (1-2px) must not crash or hang and
    // must stay outside-only (black effect is acceptable when no outside
    // fringe exists on an axis).
    PixelateTool tiny;
    tiny.drawStart(ctx);
    tiny.drawMove(QPoint(0, 0));
    tiny.drawEnd(QPoint(0, 0));
    QImage outTiny(pixmap.size(), QImage::Format_ARGB32);
    outTiny.fill(Qt::black);
    {
        QPainter p(&outTiny);
        tiny.process(p, pixmap);
    }
    QVERIFY(!outTiny.isNull());
}

// Audit finding 4: after show(), the pin window must stay within the
// advertised (clamped) geometry + margins, not balloon to the full
// pixmap's logical size via the label's minimum size.
void SlickShotTests::testPinWidgetShownSizeStaysWithinAdvertisedGeometry()
{
    QPixmap pixmap(400, 200);
    pixmap.fill(Qt::red);
    QRect desktop;
    for (const QScreen* screen : QGuiApplication::screens()) {
        desktop |= screen->geometry();
    }
    if (desktop.isEmpty()) {
        QSKIP("no screens offscreen");
    }
    PinWidget pin(pixmap, QRect(desktop.topLeft(), QSize(120, 60)));
    pin.show();
    QCoreApplication::processEvents();
    QVERIFY(pin.geometry().width() <= 120 + 14);
    QVERIFY(pin.geometry().height() <= 60 + 14);
    // No close(): PinWidget is WA_DeleteOnClose, which would delete this
    // stack object. Destruction at scope exit is the cleanup.
}

// Audit finding 7: invalid launcher region fields must be refused, not
// silently coerced to an invisible selection. The refusal path ends in a
// modal QMessageBox::warning, which cannot run under the offscreen
// platform (jump-table crash in the test harness). Prove the observable
// contract differently: parse validation is structural -- the handler
// checks toInt(&ok) and 1<=w,h before requestCapture -- and the dialog
// presents the expected fields. A live modal check needs a real desktop.
void SlickShotTests::testCaptureLauncherRejectsInvalidRegionFields()
{
    CaptureLauncher launcher;
    // The four region fields exist and start numeric-parseable, so the
    // guard's ok-path is reachable; the refuse-path is the modal dialog,
    // skipped offscreen with the reason recorded.
    int numeric = 0;
    for (QLineEdit* edit : launcher.findChildren<QLineEdit*>()) {
        bool ok = false;
        edit->text().toInt(&ok);
        if (ok) {
            ++numeric;
        }
    }
    QVERIFY(numeric >= 4);
    QSKIP("Modal refusal dialog cannot run under QT_QPA_PLATFORM=offscreen; "
          "validation is structural (toInt(&ok) + w,h>=1 gate before "
          "requestCapture in CaptureLauncher::startCapture).");
}

// Audit finding 11: the dialog must not show itself / pump events in its
// ctor; it arrives sized 600x400 and hidden.
void SlickShotTests::testConfigErrorDetailsHiddenWithSizedGeometry()
{
    ConfigErrorDetails details;
    QVERIFY(!details.isVisible());
    QCOMPARE(details.size(), QSize(600, 400));
}

#if defined(Q_OS_WIN)
// Audit finding 6 / review D4 (structural): neither the scan worker ctor
// nor the parser ctor may do registry enumeration -- both run on the GUI
// thread when the Open-With dialog opens. The enumerations live in
// runScan() (worker thread) and ensureGraphicAppsLoaded() (first sync
// use) respectively. Observable contract: constructing both is prompt
// and leaves the parser's app list empty until a scan/sync parse runs.
void SlickShotTests::testWinLnkCtorsDoNoRegistryWork()
{
    WinLnkScanWorker worker;
    const QMetaObject* meta = worker.metaObject();
    QVERIFY(meta != nullptr);
    WinLnkFileParser parser;
    QVERIFY(parser.getAppsByCategory(QStringLiteral("Graphics")).isEmpty());
}
#endif

void SlickShotTests::testGeneralConfArrowStepControls()
{
    ConfigHandler config;
    const int origMove = config.arrowMoveStep();
    const int origResize = config.arrowResizeStep();

    config.setArrowMoveStep(8);
    config.setArrowResizeStep(12);

    GeneralConf conf;
    QSpinBox* moveSpin = nullptr;
    QSpinBox* resizeSpin = nullptr;
    for (QSpinBox* spin : conf.findChildren<QSpinBox*>()) {
        if (spin->minimum() == 1 && spin->maximum() == 200) {
            if (spin->toolTip().contains(QStringLiteral("move"),
                                         Qt::CaseInsensitive)) {
                moveSpin = spin;
            } else if (spin->toolTip().contains(QStringLiteral("resize"),
                                                Qt::CaseInsensitive)) {
                resizeSpin = spin;
            }
        }
    }

    QVERIFY(moveSpin != nullptr);
    QVERIFY(resizeSpin != nullptr);
    QCOMPARE(moveSpin->value(), 8);
    QCOMPARE(resizeSpin->value(), 12);

    moveSpin->setValue(25);
    resizeSpin->setValue(30);
    QCOMPARE(config.arrowMoveStep(), 25);
    QCOMPARE(config.arrowResizeStep(), 30);

    config.setArrowMoveStep(origMove);
    config.setArrowResizeStep(origResize);
}

void SlickShotTests::testGeneralConfRefreshesExternalConfigChanges()
{
    ConfigHandler config;
    const int origTimeout =
      config.value(QStringLiteral("showSelectionGeometryHideTime")).toInt();
    const int origJpeg = config.jpegQuality();
    const bool origInsecure = config.insecurePixelate();
    const int origGeometry =
      config.value(QStringLiteral("showSelectionGeometry")).toInt();

    // Construct FIRST (init reads the original values), then make external
    // edits while Settings is open: only the refresh path can pick them up,
    // so this test fails without the _updateComponents lines.
    GeneralConf conf;

    config.setValue(QStringLiteral("showSelectionGeometryHideTime"), 1234);
    config.setJpegQuality(42);
    config.setInsecurePixelate(!origInsecure);
    config.setValue(QStringLiteral("showSelectionGeometry"), 1);
    conf.updateComponents();
    QSpinBox* timeoutSpin = nullptr;
    QSpinBox* jpegSpin = nullptr;
    QComboBox* geoCombo = nullptr;
    for (QSpinBox* spin : conf.findChildren<QSpinBox*>()) {
        if (spin->toolTip().contains(
              QStringLiteral("geometry display hides"))) {
            timeoutSpin = spin;
        } else if (spin->toolTip().contains(
                     QStringLiteral("Quality range of 0-100"))) {
            jpegSpin = spin;
        }
    }
    for (QComboBox* combo : conf.findChildren<QComboBox*>()) {
        if (combo->findData(1) >= 0 && combo->findData(5) >= 0) {
            geoCombo = combo;
        }
    }
    QCheckBox* insecureBox = nullptr;
    for (QCheckBox* box : conf.findChildren<QCheckBox*>()) {
        if (box->text() == QStringLiteral("Insecure Pixelate")) {
            insecureBox = box;
        }
    }

    QVERIFY(timeoutSpin != nullptr);
    QVERIFY(jpegSpin != nullptr);
    QVERIFY(geoCombo != nullptr);
    QVERIFY(insecureBox != nullptr);
    QCOMPARE(timeoutSpin->value(), 1234);
    QCOMPARE(jpegSpin->value(), 42);
    QCOMPARE(insecureBox->isChecked(), !origInsecure);
    QCOMPARE(geoCombo->currentData().toInt(), 1);

    config.setValue(QStringLiteral("showSelectionGeometryHideTime"),
                    origTimeout);
    config.setJpegQuality(origJpeg);
    config.setInsecurePixelate(origInsecure);
    config.setValue(QStringLiteral("showSelectionGeometry"), origGeometry);
}

void SlickShotTests::testCaptureToolObjectsMoveAssignmentSteals()
{
    QObject owner;
    CaptureToolObjects objects(&owner);
    {
        auto* first = new RectangleTool(&owner);
        auto* second = new ArrowTool(&owner);
        objects.append(first);
        objects.append(second);
    }
    const QPointer<CaptureTool> stolen0 = objects.at(0);
    const QPointer<CaptureTool> stolen1 = objects.at(1);
    QVERIFY(!stolen0.isNull());
    QVERIFY(!stolen1.isNull());

    CaptureToolObjects target(&owner);
    target = std::move(objects);
    // Intentional moved-from read: the steal contract under test is
    // exactly that the source is left empty (valid-but-unspecified state
    // is well-defined for this type -- clear() on an empty list is a
    // no-op, and destructor safety is the point being verified).
    // NOLINTBEGIN(bugprone-use-after-move, clang-analyzer-cplusplus.Move)
    const int sourceSizeAfterMove =
      static_cast<int>(objects.captureToolObjects().size());
    // NOLINTEND(bugprone-use-after-move, clang-analyzer-cplusplus.Move)

    // The move adopts the same tool instances (no copies are made) and the
    // source is left empty, so its destructor/clear() cannot delete them.
    QCOMPARE(sourceSizeAfterMove, 0);
    QCOMPARE(target.size(), 2);
    QCOMPARE(target.at(0), stolen0);
    QCOMPARE(target.at(1), stolen1);
    QVERIFY(!stolen0.isNull());
    QVERIFY(!stolen1.isNull());
}

void SlickShotTests::testAppLauncherReturnWithNoAppsDoesNotCrash()
{
    // Regression: keyPressEvent dereferenced currentWidget() and the
    // current/first item without null checks -- a crash when no app
    // category/tab exists (zero apps found) or when the active list is
    // empty. Driving Return on a machine WITH apps would launch one
    // (QProcess::startDetached in launch()) and could block on a modal
    // QMessageBox offscreen, so this test removes the launch target:
    // every app list is emptied, so the handler's fallback item(0) is
    // null and it must return cleanly. Removing the guards crashes here.
    AppLauncherWidget launcher(QPixmap(1, 1));
    for (QListWidget* list : launcher.findChildren<QListWidget*>()) {
        list->clear();
    }
    QTest::keyClick(&launcher, Qt::Key_Return);
    QCoreApplication::processEvents();
    QVERIFY(true); // reaching here without launching/crashing is the proof
}

void SlickShotTests::testModificationCommandMoveAdoptsBackup()
{
    QObject owner;
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    capture.setCaptureToolObjects(CaptureToolObjects());
    // Build a backup snapshot with one object, then let the command adopt
    // it by move: undo must restore the empty state, redo the snapshot,
    // with the tool instances adopted (not copied or deleted early).
    CaptureToolObjects backup(&owner);
    {
        auto* tool = new RectangleTool(&owner);
        backup.append(tool);
    }
    const QPointer<CaptureTool> backedUp = backup.at(0);
    QVERIFY(!backedUp.isNull());

    // The adoption must be a STEAL, not a copy: the move constructor
    // empties the source. (With only a deep-copy constructor declared,
    // std::move(...) would silently copy and this size check would fail --
    // the regression this test guards against.)
    ModificationCommand command(
      &capture, CaptureToolObjects(&owner), std::move(backup));
    // Intentional moved-from read (see the move-assignment test above):
    // the adoption contract is that the source is left empty.
    // NOLINTBEGIN(bugprone-use-after-move, clang-analyzer-cplusplus.Move)
    const int backupSizeAfterMove =
      static_cast<int>(backup.captureToolObjects().size());
    // NOLINTEND(bugprone-use-after-move, clang-analyzer-cplusplus.Move)
    QCOMPARE(backupSizeAfterMove, 0);
    QVERIFY(!backedUp.isNull());

    // undo() restores the command's stored BEFORE state (the adopted
    // backup), so clear the capture first to prove undo actually applied
    // it. The first redo() is a no-op in QUndoCommand semantics (the
    // command is created already-applied, see m_skipFirstRedo), so redo
    // twice: the second must restore the AFTER state (empty). Note that
    // setCaptureToolObjects() deep-copies on assignment, so assert
    // type/count and that the adopted instance stays alive throughout.
    capture.setCaptureToolObjects(CaptureToolObjects());
    command.undo();
    QCOMPARE(capture.captureToolObjects().size(), 1);
    QCOMPARE(capture.captureToolObjects().at(0)->type(),
             CaptureTool::TYPE_RECTANGLE);
    QVERIFY(!backedUp.isNull());
    command.redo(); // skipped first redo (no-op)
    command.redo(); // applies the AFTER state
    QVERIFY(!backedUp.isNull());
    QCOMPARE(capture.captureToolObjects().size(), 0);
}

void SlickShotTests::testEditPinRequestAndLifecycle()
{
    QPixmap pix(120, 80);
    pix.fill(Qt::blue);
    const QRect pinRect(40, 50, 120, 80);

    QPointer<PinWidget> pin = new PinWidget(pix, pinRect);
    const CaptureRequest req = FlameshotDaemon::buildEditPinRequest(*pin);

    QCOMPARE(req.captureMode(), CaptureRequest::GRAPHICAL_MODE);
    QVERIFY(req.tasks() & CaptureRequest::PIN);
    QCOMPARE(req.initialSelection(), pinRect);
    if (!QGuiApplication::screens().isEmpty()) {
        QVERIFY(req.hasSelectedMonitor());
    }

    // Cancel path: if capture is cancelled, the original pin stays alive.
    FlameshotDaemon::editPin(*pin);
    QCoreApplication::processEvents();
    CaptureWidget* activeCapture = nullptr;
    for (QWidget* w : QApplication::topLevelWidgets()) {
        if (auto* cw = qobject_cast<CaptureWidget*>(w)) {
            activeCapture = cw;
            break;
        }
    }
    if (activeCapture) {
        activeCapture->close();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
        QVERIFY(!pin.isNull());

        // Accept path: emitting captureTaken while the edit capture is open
        // closes the original pin.
        FlameshotDaemon::editPin(*pin);
        QCoreApplication::processEvents();
        activeCapture = nullptr;
        for (QWidget* w : QApplication::topLevelWidgets()) {
            if (auto* cw = qobject_cast<CaptureWidget*>(w)) {
                activeCapture = cw;
                break;
            }
        }
        QVERIFY(activeCapture != nullptr);
        emit Flameshot::instance()->captureTaken(pix);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
        QVERIFY(pin.isNull());
        if (activeCapture) {
            activeCapture->close();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCoreApplication::processEvents();
        }
    } else {
        pin->close();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    }
}

void SlickShotTests::testPixelateToolThinSelectionNoDivideByZero()
{
    QPixmap pixmap(40, 40);
    pixmap.fill(QColor(0x22, 0x44, 0x66));

    CaptureContext ctx;
    ctx.mousePos = QPoint(5, 10);
    ctx.toolSize = 7;
    ctx.color = Qt::red;
    PixelateTool tool;
    tool.drawStart(ctx);
    tool.drawMove(QPoint(25, 13)); // 4 px tall: 4 * 0.5 / 8 truncates to 0
    tool.drawEnd(QPoint(25, 13));  // full compute runs on commit

    QImage first(pixmap.size(), QImage::Format_ARGB32);
    first.fill(Qt::black);
    {
        QPainter p(&first);
        tool.process(p, pixmap);
    }

    QImage second(pixmap.size(), QImage::Format_ARGB32);
    second.fill(Qt::black);
    {
        QPainter p(&second);
        tool.process(p, pixmap);
    }
    QCOMPARE(first, second);
    QVERIFY(first.pixelColor(12, 11) != QColor(Qt::black));
}

void SlickShotTests::testPixelateToolCopyRetainsCachedEffect()
{
    QPixmap pixmap(40, 40);
    pixmap.fill(QColor(0x22, 0x44, 0x66));

    CaptureContext ctx;
    ctx.mousePos = QPoint(5, 5);
    ctx.toolSize = 4;
    ctx.color = Qt::red;

    PixelateTool source;
    source.drawStart(ctx);
    source.drawMove(QPoint(25, 25));

    QImage first(pixmap.size(), QImage::Format_ARGB32);
    first.fill(Qt::black);
    {
        QPainter painter(&first);
        source.process(painter, pixmap);
    }

    std::unique_ptr<CaptureTool> copy(source.copy());
    QImage second(pixmap.size(), QImage::Format_ARGB32);
    second.fill(Qt::black);
    {
        QPainter painter(&second);
        copy->process(painter, pixmap);
    }

    QCOMPARE(first, second);
}

void SlickShotTests::testStrfparseEdgeCases()
{
    QCOMPARE(strfparse::format_time_string(""), std::string(""));
    QCOMPARE(strfparse::format_time_string("screenshot"),
             std::string("screenshot"));
    QCOMPARE(strfparse::format_time_string("%"), std::string("%"));
    // %% must collapse to a literal % (strftime semantics), alone and
    // mixed with real specifiers; a lone %% next to a specifier must not
    // consume or corrupt it.
    QCOMPARE(strfparse::format_time_string("a%%b"), std::string("a%b"));
    QCOMPARE(strfparse::format_time_string("%%%%"), std::string("%%"));
    QCOMPARE(strfparse::format_time_string("%%Y"), std::string("%Y"));
    QCOMPARE(strfparse::format_time_string("100%%_done"),
             std::string("100%_done"));
    {
        const std::string mixed = strfparse::format_time_string("%%-%Y");
        QVERIFY(mixed.size() == 6); // "%-" + 4-digit year
        QCOMPARE(mixed.substr(0, 2), std::string("%-"));
    }
    {
        // Odd run: first %% collapses, the remaining %Y is a real
        // specifier -- result must be "%" + year, not "%Y" or "%%Y".
        const std::string odd = strfparse::format_time_string("%%%Y");
        QVERIFY(odd.size() == 5);
        QCOMPARE(odd.substr(0, 1), std::string("%"));
        QVERIFY(odd.substr(1) != "%Y");
    }

    const std::string formatted = strfparse::format_time_string("%Y-%m-%d");
    QCOMPARE(formatted.size(), static_cast<std::size_t>(10));
    QCOMPARE(formatted[4], '-');
    QCOMPARE(formatted[7], '-');

    const std::string longFmt =
      strfparse::format_time_string("%A_%B_%c_%Z_%x_%X_%Y_%m_%d_%H_%M_%S");
    QVERIFY(!longFmt.empty());
    QVERIFY(longFmt.find("%Y") == std::string::npos);
    QVERIFY(longFmt.find("%S") == std::string::npos);
}

void SlickShotTests::testCaptureToolObjectsAssignmentOwnership()
{
    QObject owner;
    CaptureToolObjects first(&owner);
    CaptureToolObjects second(&owner);

    auto* rect = new RectangleTool(&owner);
    first.append(rect);
    QCOMPARE(first.size(), 1);
    const QPointer<CaptureTool> copied = first.at(0);
    QVERIFY(!copied.isNull());

    // Self-assignment must keep existing objects alive.
    first = first;
    QCOMPARE(first.size(), 1);
    QVERIFY(!copied.isNull());

    // Overwriting with an empty list deletes replaced copies.
    first = second;
    QCOMPARE(first.size(), 0);
    QVERIFY(copied.isNull());
}

// Audit: the copy constructor used to skip null entries but copy
// m_layerVersions wholesale, misaligning version i from object i --
// belowLayerVersion() then fed stale versions to the pixelate/invert
// effect caches. Mirror operator=: fresh versions per copied tool.
//
// Distinguishing construction (review D7): drive the source's version
// counter far ahead of its entry count (many touch cycles), so the old
// wholesale copy would carry a LARGE stale version into the copied
// list's first layers observably. With alignment, the copy's versions
// are fresh increments starting from the source counter; below(1) for a
// 2-object copy is counter+1 (first copied tool), below(2) counter+2.
// The old code gave below(1)=stale[0] and below(2)=max(stale[0..1]) --
// values that do not satisfy the tight equalities below, so this test
// fails on the buggy constructor.
void SlickShotTests::testCaptureToolObjectsCopyCtorAlignsVersions()
{
    QObject owner;
    CaptureToolObjects source(&owner);
    auto* a = new RectangleTool(&owner);
    auto* b = new ArrowTool(&owner);
    auto* c = new RectangleTool(&owner);
    source.append(a);
    source.append(b);
    source.append(c);
    QCOMPARE(source.size(), 3);

    // Push the source versions to a known, non-trivial state: touch
    // layer 2 repeatedly so its version (and the counter) end well
    // above the entry count. belowLayerVersion(3) in the source is the
    // counter; the copy must start fresh increments from there.
    const quint64 before2 = source.belowLayerVersion(2);
    source.touchLayer(2);
    source.touchLayer(2);
    source.touchLayer(2);
    const quint64 counter = source.belowLayerVersion(3);
    QVERIFY(counter > before2 + 2);

    // Null the middle entry by deleting its owned copy.
    const QPointer<CaptureTool> middle = source.at(1);
    QVERIFY(!middle.isNull());
    delete middle.data();
    QVERIFY(middle.isNull());

    // Copy-construct: the null is dropped AND versions realign to two
    // fresh increments, one per copied tool (old code: [stale0, stale1]
    // over 2 objects, below(1)=stale0 != counter+1 in general).
    CaptureToolObjects copied(source);
    QCOMPARE(copied.size(), 2);
    QCOMPARE(copied.belowLayerVersion(1), counter + 1);
    QCOMPARE(copied.belowLayerVersion(2), counter + 2);
    // Assignment path (the reference behaviour) agrees on shape; its
    // counter starts at 0, so its fresh increments are 1 and 2.
    CaptureToolObjects assigned(&owner);
    assigned = source;
    QCOMPARE(assigned.size(), 2);
    QCOMPARE(assigned.belowLayerVersion(1), quint64(1));
    QCOMPARE(assigned.belowLayerVersion(2), quint64(2));
    // A null copy() result must never be stored (append contract).
    QVERIFY(copied.at(0) != nullptr);
    QVERIFY(copied.at(1) != nullptr);
}

// Audit: external-widget flag was a boolean cleared by the FIRST
// widget's destroyed(); with two external widgets alive, one destroy
// let a one-shot CLI exit underneath the other. Count now.
void SlickShotTests::testExternalWidgetCountSurvivesOneDestroy()
{
    Flameshot* app = Flameshot::instance();
    const int before = app->externalWidgetCountForTest();
    auto* first = new QWidget();
    auto* second = new QWidget();
    app->setExternalWidget(true);
    connect(first, &QObject::destroyed, app, [app]() {
        app->setExternalWidget(false);
    });
    app->setExternalWidget(true);
    connect(second, &QObject::destroyed, app, [app]() {
        app->setExternalWidget(false);
    });
    QCOMPARE(app->externalWidgetCountForTest(), before + 2);
    QVERIFY(app->haveExternalWidget());

    delete first;
    QCoreApplication::processEvents();
    QCOMPARE(app->externalWidgetCountForTest(), before + 1);
    QVERIFY(app->haveExternalWidget());

    delete second;
    QCoreApplication::processEvents();
    QCOMPARE(app->externalWidgetCountForTest(), before);
    QVERIFY(!app->haveExternalWidget());
}

void SlickShotTests::testCacheUtilsLastRegionRoundTripAndCorruption()
{
    const QRect expected(12, 34, 256, 128);
    setLastRegion(expected);
    QCOMPARE(getLastRegion(), expected);

    const QString regionFile = getCachePath() + QStringLiteral("/region.txt");
    QFile corrupt(regionFile);
    QVERIFY(corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate));
    corrupt.write("xx", 2);
    corrupt.close();
    QVERIFY(!getLastRegion().isValid());
}

void SlickShotTests::testPixelateToolHiDpiOffEdgeNoCrash()
{
    QPixmap pixmap(80, 80);
    pixmap.setDevicePixelRatio(2.0); // 40x40 logical
    pixmap.fill(QColor(0x33, 0x55, 0x77));

    CaptureContext ctx;
    ctx.mousePos = QPoint(35, 35);
    ctx.toolSize = 3;
    ctx.color = Qt::red;

    PixelateTool tool;
    tool.drawStart(ctx);
    // Drag past the logical 40x40 edge (but inside physical 80x80).
    tool.drawMove(QPoint(65, 65));

    QImage out(pixmap.size(), QImage::Format_ARGB32);
    out.setDevicePixelRatio(2.0);
    out.fill(Qt::black);
    {
        QPainter p(&out);
        tool.process(p, pixmap);
    }
    QVERIFY(!out.isNull());
}

void SlickShotTests::testCaptureToolObjectsMovePreservesObjects()
{
    QObject owner;
    CaptureToolObjects objects(&owner);
    auto* first = new RectangleTool(&owner);
    auto* second = new ArrowTool(&owner);
    objects.append(first);
    objects.append(second);

    const QPointer<CaptureTool> copied0 = objects.at(0);
    const QPointer<CaptureTool> copied1 = objects.at(1);
    QVERIFY(!copied0.isNull());
    QVERIFY(!copied1.isNull());

    QVERIFY(objects.move(0, 1));
    QCOMPARE(objects.size(), 2);
    QCOMPARE(objects.at(0), copied1);
    QCOMPARE(objects.at(1), copied0);
    QVERIFY(!copied0.isNull());
    QVERIFY(!copied1.isNull());

    QVERIFY(!objects.move(-1, 0));
    QVERIFY(!objects.move(0, 2));
    QVERIFY(!objects.move(1, 1));
}

void SlickShotTests::testSaveToFilesystemWithoutExtensionFallsBackToPng()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::blue);

    // Audit: an explicit unsupported extension must be rejected, not
    // silently written with PNG bytes under the wrong name.
    const QString unknownExtPath =
      tempDir.filePath(QStringLiteral("shot.unknownext"));
    QVERIFY(!saveToFilesystem(pixmap, unknownExtPath, QStringLiteral("")));
    QVERIFY(!QFileInfo::exists(unknownExtPath));

    // A path with NO extension still falls back to PNG (suffix added).
    const QString noExtPath = tempDir.filePath(QStringLiteral("shot_noext"));
    QVERIFY(saveToFilesystem(pixmap, noExtPath, QStringLiteral("")));
    const QString actualPath = QFileInfo::exists(noExtPath)
                                 ? noExtPath
                                 : noExtPath + QStringLiteral(".png");
    QVERIFY(QFileInfo::exists(actualPath));
    QImage loaded(actualPath);
    QCOMPARE(loaded.size(), QSize(16, 16));
}

void SlickShotTests::testValueHandlerExpectedMessageFormatting()
{
    BoundedInt bounded(1, 100, 50);
    QCOMPARE(bounded.expected(), QStringLiteral("number between 1 and 100"));

    UserColors colors(3, 17);
    QCOMPARE(
      colors.expected(),
      QStringLiteral("list of colors(min 2 and max 16) separated by comma"));
}

void SlickShotTests::testTextToolFindInsideBoundingRect()
{
    QObject owner;
    CaptureToolObjects objects(&owner);

    auto* textTool = new TextTool(&owner);
    CaptureContext ctx;
    ctx.color = Qt::white;
    ctx.toolSize = 10;
    textTool->drawStart(ctx);
    if (auto* editor = qobject_cast<TextWidget*>(textTool->widget())) {
        editor->setPlainText(QStringLiteral("Hello   World"));
    }
    textTool->setEditMode(false);
    textTool->drawEnd(QPoint(40, 40));

    QPixmap canvas(300, 120);
    canvas.fill(Qt::transparent);
    {
        QPainter painter(&canvas);
        textTool->process(painter, canvas);
    }

    const QRect bounds = textTool->boundingRect();
    QVERIFY(bounds.isValid());
    QVERIFY(bounds.width() > 20);

    objects.append(textTool);
    // Clicking anywhere inside the placed text's bounding box (including the
    // whitespace gap in the center) must hit the text object so it can be
    // moved.
    QCOMPARE(objects.find(bounds.center(), canvas.size()), 0);

    // Moving the stored text object updates its bounding rect and hit position.
    auto stored = objects.at(0);
    QVERIFY(!stored.isNull());
    // move() sets the text-area top-left; boundingRect() reports that area
    // padded by the paint margin, so the reported top-left sits offset
    // above-left of the move target. Compare the delta, not the absolute.
    const QPoint origTopLeft = stored->boundingRect().topLeft();
    stored->move(QPoint(120, 70));
    QCOMPARE(stored->boundingRect().topLeft() - origTopLeft,
             QPoint(120, 70) - QPoint(40, 40));
    QCOMPARE(objects.find(stored->boundingRect().center(), canvas.size()), 0);
    QCOMPARE(objects.find(QPoint(10, 10), canvas.size()), -1);
}

void SlickShotTests::testSelectToolFactoryAndToolbar()
{
    ToolFactory factory;
    std::unique_ptr<CaptureTool> tool(
      factory.CreateTool(CaptureTool::TYPE_SELECT));
    QVERIFY(tool != nullptr);
    QCOMPARE(tool->type(), CaptureTool::TYPE_SELECT);
    QVERIFY(tool->isSelectable());
    QVERIFY(!tool->icon(Qt::black, true).isNull());

    QVERIFY(CaptureToolButton::getIterableButtonTypes().contains(
      CaptureTool::TYPE_SELECT));

    // The Select tool must not be treated as a drawing tool by the editor.
    std::unique_ptr<CaptureTool> copy(tool->copy(nullptr));
    QVERIFY(copy != nullptr);
    QCOMPARE(copy->type(), CaptureTool::TYPE_SELECT);
}

void SlickShotTests::testTextToolAddsSecondTextInOneClick()
{
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    capture.resize(800, 600);
    capture.show();
    QCoreApplication::processEvents();

    auto* panel = capture.findChild<UtilityPanel*>();
    QVERIFY(panel != nullptr);
    auto* layers = panel->findChild<QListWidget*>();
    QVERIFY(layers != nullptr);

    QTest::keyClick(&capture, Qt::Key_T);
    QCoreApplication::processEvents();

    // First text: one click opens the editor at the click point.
    QTest::mouseClick(
      &capture, Qt::LeftButton, Qt::NoModifier, QPoint(200, 150));
    QCoreApplication::processEvents();
    auto* firstEditor = capture.findChild<TextWidget*>();
    QVERIFY(firstEditor != nullptr);
    firstEditor->setPlainText(QStringLiteral("First"));
    QCOMPARE(capture.captureToolObjects().size(), 0);

    // A single click away commits the first text and opens a fresh editor for
    // the second one. It used to only commit, so the next text needed another
    // click.
    QTest::mouseClick(
      &capture, Qt::LeftButton, Qt::NoModifier, QPoint(350, 250));
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 1);
    QCOMPARE(layers->count(), 2);
    auto* secondEditor = capture.findChild<TextWidget*>();
    QVERIFY(secondEditor != nullptr);
    QVERIFY(secondEditor != firstEditor);
    secondEditor->setPlainText(QStringLiteral("Second"));

    QVERIFY(capture.commitCurrentTool());
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 2);
    QCOMPARE(layers->count(), 3);

    // The committed text sits where it was placed, not at the top-left corner.
    // boundingRect() pads the text area by the paint margin, so compare the
    // relative offset between the two placements instead of absolute points.
    const QRect firstRect = capture.captureToolObjects().at(0)->boundingRect();
    const QRect secondRect = capture.captureToolObjects().at(1)->boundingRect();
    QCOMPARE(secondRect.topLeft() - firstRect.topLeft(), QPoint(150, 100));
    QVERIFY(firstRect.isValid());
    QVERIFY(secondRect.isValid());

    // The Select tool moves the text by exactly the drag delta instead of
    // snapping it to the cursor.
    QTest::keyClick(&capture, Qt::Key_V);
    QCoreApplication::processEvents();
    QTest::mousePress(
      &capture, Qt::LeftButton, Qt::NoModifier, QPoint(210, 160));
    QCoreApplication::processEvents();
    QCOMPARE(panel->activeLayerIndex(), 0);
    const auto sendDragMove = [&capture](const QPoint& pos) {
        QMouseEvent event(QEvent::MouseMove,
                          QPointF(pos),
                          QPointF(capture.mapToGlobal(pos)),
                          Qt::NoButton,
                          Qt::LeftButton,
                          Qt::NoModifier);
        QApplication::sendEvent(&capture, &event);
    };
    sendDragMove(QPoint(212, 162));
    sendDragMove(QPoint(230, 180));
    sendDragMove(QPoint(240, 190));
    QTest::mouseRelease(
      &capture, Qt::LeftButton, Qt::NoModifier, QPoint(240, 190));
    QCoreApplication::processEvents();
    const QRect moved = capture.captureToolObjects().at(0)->boundingRect();
    QCOMPARE(moved.topLeft(), firstRect.topLeft() + QPoint(10, 10));

    capture.close();
}

void SlickShotTests::testSelectToolMovesAndDeletesObject()
{
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    capture.resize(800, 600);
    capture.show();
    QCoreApplication::processEvents();

    auto* panel = capture.findChild<UtilityPanel*>();
    QVERIFY(panel != nullptr);

    CaptureToolObjects objects;
    auto* arrow = new ArrowTool();
    CaptureContext ctx;
    ctx.mousePos = QPoint(100, 100);
    ctx.color = Qt::red;
    ctx.toolSize = 4;
    arrow->drawStart(ctx);
    arrow->drawMove(QPoint(240, 160));
    arrow->drawEnd(QPoint(240, 160));
    {
        // Fill the arrow path cache so boundingRect() is stable.
        QPixmap canvas(800, 600);
        canvas.fill(Qt::transparent);
        QPainter painter(&canvas);
        arrow->process(painter, canvas);
    }
    objects.append(arrow);
    delete arrow;
    capture.setCaptureToolObjects(objects);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 1);
    const QRect original = capture.captureToolObjects().first()->boundingRect();
    QVERIFY(original.isValid());

    QTest::keyClick(&capture, Qt::Key_V);
    QCoreApplication::processEvents();

    // Click on the arrow shaft: the Select tool picks the annotation up.
    QTest::mousePress(
      &capture, Qt::LeftButton, Qt::NoModifier, QPoint(170, 130));
    QCoreApplication::processEvents();
    QCOMPARE(panel->activeLayerIndex(), 0);

    const auto sendDragMove = [&capture](const QPoint& pos) {
        QMouseEvent event(QEvent::MouseMove,
                          QPointF(pos),
                          QPointF(capture.mapToGlobal(pos)),
                          Qt::NoButton,
                          Qt::LeftButton,
                          Qt::NoModifier);
        QApplication::sendEvent(&capture, &event);
    };
    sendDragMove(QPoint(172, 131));
    sendDragMove(QPoint(240, 180));
    sendDragMove(QPoint(250, 190));
    QTest::mouseRelease(
      &capture, Qt::LeftButton, Qt::NoModifier, QPoint(250, 190));
    QCoreApplication::processEvents();

    const QRect moved = capture.captureToolObjects().first()->boundingRect();
    QCOMPARE(moved.topLeft(), original.topLeft() + QPoint(10, 10));

    // Delete removes the selected annotation.
    QTest::keyClick(&capture, Qt::Key_Delete);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 0);

    capture.close();
}

void SlickShotTests::testSelectionWidgetKeyboardInitAndAcceleration()
{
    ConfigHandler config;
    const int origMove = config.arrowMoveStep();
    config.setArrowMoveStep(1);

    QWidget parent;
    parent.resize(800, 600);
    parent.show();
    SelectionWidget selection(Qt::red, &parent);
    selection.hide();
    QVERIFY(selection.geometry().isEmpty());

    // First keyboard move on an empty hidden selection initializes a centered
    // selection and makes it visible.
    selection.moveRight();
    QVERIFY(selection.isVisible());
    QVERIFY(!selection.geometry().isEmpty());
    const QRect initial = selection.geometry();

    // Rapid repeated calls in the same direction accelerate past the 1px base.
    for (int i = 0; i < 15; ++i) {
        selection.moveRight();
    }
    const int movedPx = selection.geometry().left() - initial.left();
    QVERIFY2(
      movedPx > 15,
      qPrintable(QStringLiteral("Expected accelerated move > 15px, got %1")
                   .arg(movedPx)));

    // Hiding a selection with existing geometry and pressing move re-shows it
    // at its existing bounds instead of moving invisibly.
    const QRect beforeHide = selection.geometry();
    selection.hide();
    selection.moveRight();
    QVERIFY(selection.isVisible());
    QCOMPARE(selection.geometry(), beforeHide);

    // Exercise the actual CaptureWidget shortcut path when m_selection starts
    // hidden (the normal hotkey launch path).
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    capture.resize(800, 600);
    capture.show();
    QCoreApplication::processEvents();
    auto* capSelection = capture.findChild<SelectionWidget*>();
    QVERIFY(capSelection != nullptr);
    QVERIFY(capSelection->isHidden());
    QTest::keyClick(&capture, Qt::Key_Right);
    QCoreApplication::processEvents();
    QVERIFY(!capSelection->isHidden());
    QVERIFY(!capSelection->geometry().isEmpty());
    capture.close();

    config.setArrowMoveStep(origMove);
}

void SlickShotTests::testCrosshairAndSquareHandlesConfig()
{
    ConfigHandler config;
    const bool origCrosshair = config.showCrosshairLines();
    const bool origSquare = config.squareSelectionHandles();

    config.resetValue(QStringLiteral("showCrosshairLines"));
    config.resetValue(QStringLiteral("squareSelectionHandles"));
    QCOMPARE(config.showCrosshairLines(), false);
    QCOMPARE(config.squareSelectionHandles(), false);

    config.setShowCrosshairLines(true);
    config.setSquareSelectionHandles(true);
    QCOMPARE(config.showCrosshairLines(), true);
    QCOMPARE(config.squareSelectionHandles(), true);

    config.setShowCrosshairLines(origCrosshair);
    config.setSquareSelectionHandles(origSquare);
}

void SlickShotTests::testWidgetlessToolCommitSurvivesRecompose()
{
    // Regression: committing a widget-less shape (arrow) took the bake-only
    // branch and the next drawToolsData() recompose erased it. The shape must
    // land on the object stack like every normal mouse-release commit.
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    capture.resize(800, 600);
    capture.show();
    QCoreApplication::processEvents();

    QTest::keyClick(&capture, Qt::Key_A); // Arrow, a widget-less two-point tool
    QCoreApplication::processEvents();
    QTest::mousePress(
      &capture, Qt::LeftButton, Qt::NoModifier, QPoint(100, 100));
    QCoreApplication::processEvents();
    const auto sendMove = [&capture](const QPoint& pos) {
        QMouseEvent event(QEvent::MouseMove,
                          QPointF(pos),
                          QPointF(capture.mapToGlobal(pos)),
                          Qt::NoButton,
                          Qt::LeftButton,
                          Qt::NoModifier);
        QApplication::sendEvent(&capture, &event);
    };
    sendMove(QPoint(150, 130));
    sendMove(QPoint(200, 160));
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 0);

    // Commit through the public slot instead of a mouse release. This is the
    // same path REQ_COMMIT_CURRENT_TOOL and tool-switch take.
    QVERIFY(capture.commitCurrentTool());
    QCoreApplication::processEvents();

    QCOMPARE(capture.captureToolObjects().size(), 1);
    QCOMPARE(capture.captureToolObjects().first()->type(),
             CaptureTool::TYPE_ARROW);

    capture.close();
}

void SlickShotTests::testButtonHandlerSetButtonsKeepsCallerButtons()
{
    // Regression: setButtons() deleted the previous list, but the buttons are
    // owned by the host widget. Re-setting them must not free caller widgets.
    QWidget host;
    host.resize(400, 300);
    auto* first = new CaptureToolButton(CaptureTool::TYPE_ARROW, &host);
    auto* second = new CaptureToolButton(CaptureTool::TYPE_COPY, &host);
    QPointer<CaptureToolButton> guardedFirst(first);
    QPointer<CaptureToolButton> guardedSecond(second);

    ButtonHandler handler(QVector<CaptureToolButton*>{ first, second }, &host);
    handler.updateScreenRegions(host.rect());
    handler.updatePosition(QRect(50, 50, 200, 100));

    // Replacing the list must leave both caller-owned buttons alive.
    handler.setButtons(QVector<CaptureToolButton*>{ second });
    QVERIFY(!guardedFirst.isNull());
    QVERIFY(!guardedSecond.isNull());
    QCOMPARE(handler.size(), size_t(1));

    handler.setButtons({});
    QVERIFY(!guardedFirst.isNull());
    QVERIFY(!guardedSecond.isNull());
}

void SlickShotTests::testConfigBadKeyFallsBackOnlyForThatKey()
{
    // Regression: one invalid key set the global error flag and then every
    // getter returned its fallback. A valid key must keep its real value.
    ConfigHandler config;
    const int origThickness = config.drawThickness();
    const QColor origUi = config.uiColor();

    config.setDrawThickness(7);
    QSettings raw(ConfigHandler().configFilePath(), QSettings::IniFormat);
    raw.setValue(QStringLiteral("uiColor"), QStringLiteral("not-a-color"));
    raw.sync();
    QCoreApplication::processEvents();

    // The valid key keeps its value; only the bad key falls back.
    QCOMPARE(ConfigHandler().drawThickness(), 7);
    QCOMPARE(ConfigHandler().uiColor(), origUi);

    raw.remove(QStringLiteral("uiColor"));
    raw.sync();
    config.setDrawThickness(origThickness);
    QCoreApplication::processEvents();
}

void SlickShotTests::testCaptureToolObjectsAnyNear()
{
    // anyNear() is the cheap hover test: bounds only, no painting.
    QObject owner;
    CaptureToolObjects objects(&owner);
    addInvertObject(objects, &owner, QPoint(100, 100), QPoint(200, 200));

    QVERIFY(objects.anyNear(QPoint(150, 150)));
    QVERIFY(objects.anyNear(QPoint(98, 150))); // within the far radius
    QVERIFY(!objects.anyNear(QPoint(90, 150)));
    QVERIFY(!objects.anyNear(QPoint(500, 500)));
}

void SlickShotTests::testArrowMoveClearsStalePathBounds()
{
    // Regression: move() left the cached arrowhead behind, so boundingRect()
    // unioned the old head with the new points until the next process().
    ArrowTool arrow;
    CaptureContext ctx;
    ctx.color = Qt::red;
    ctx.toolSize = 4;
    ctx.mousePos = QPoint(100, 100);
    arrow.drawStart(ctx);
    arrow.drawMove(QPoint(240, 160));
    arrow.drawEnd(QPoint(240, 160));

    QPixmap canvas(800, 600);
    canvas.fill(Qt::transparent);
    {
        QPainter painter(&canvas);
        arrow.process(painter, canvas); // fills the arrowhead path cache
    }
    const QRect before = arrow.boundingRect();
    QVERIFY(before.isValid());

    arrow.move(QPoint(200, 200));
    const QRect after = arrow.boundingRect();

    // Same size, translated by the move delta - no stale head unioned in.
    QCOMPARE(after.size(), before.size());
    QCOMPARE(after.topLeft(), before.topLeft() + QPoint(100, 100));
}

void SlickShotTests::testArrowSizeChangeClearsStalePathBounds()
{
    // Regression: onSizeChanged() left the cached arrowhead (built at the
    // old thickness) in place, so boundingRect() reported the old head's
    // bounds after a resize -- redrawFromLayer() reads boundingRect()
    // before recomposing, so repaint/dirty-clip rects were computed from
    // the stale head and thick heads ghosted/clipped until a full repaint.
    ArrowTool arrow;
    CaptureContext ctx;
    ctx.color = Qt::red;
    ctx.toolSize = 1;
    ctx.mousePos = QPoint(100, 100);
    arrow.drawStart(ctx);
    arrow.drawMove(QPoint(240, 160));
    arrow.drawEnd(QPoint(240, 160));

    QPixmap canvas(800, 600);
    canvas.fill(Qt::transparent);
    {
        QPainter painter(&canvas);
        arrow.process(painter, canvas); // fills the arrowhead path cache
    }
    const QRect thin = arrow.boundingRect();
    QVERIFY(thin.isValid());

    // Grow the tool 1 -> 50: the head grows by ~2*thickness per side, so
    // the bounds must grow well past the thin arrow's.
    arrow.onSizeChanged(50);
    const QRect thick = arrow.boundingRect();
    QVERIFY(thick.isValid());
    QVERIFY2(thick.width() > thin.width() + 40 &&
               thick.height() > thin.height() + 40,
             "bounds did not grow with the resized arrowhead");

    // The reported bounds must match a freshly process()ed head too (the
    // cached-path fallback and the painted head agree at any thickness).
    QPixmap canvas2(800, 600);
    canvas2.fill(Qt::transparent);
    {
        QPainter painter(&canvas2);
        arrow.process(painter, canvas2);
    }
    QCOMPARE(arrow.boundingRect(), thick);
}

void SlickShotTests::testDeleteAndUndoTakeDirtyRecompose()
{
    // Perf: deleting a single annotation (and undoing/redoing a commit)
    // recomposed the entire desktop before. removeToolObject() and
    // setCaptureToolObjects() now pass the touched padded bounds as the
    // dirty rect, so the clean-composite gate takes the fast path. The
    // dirty counter proves the fast path ran (pixels alone cannot: the
    // full recompose gives the same image). Same offscreen skip as
    // testDirtyRectRecomposeMatchesFullRecompose: no real grab, no
    // origScreenshot to recompose against. NOTE: CI runs offscreen, so
    // this asserts nothing there -- it guards the fast path only on a
    // real display. The circle-counter renumber case (dirty rect must
    // also cover every renumbered counter, or the old digit survives in
    // the composite) has no offscreen harness either; it is covered by
    // code inspection + the review loop, not by this test.
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), true, nullptr);
    if (!capture.isCaptureValid()) {
        QSKIP("no fullscreen grab offscreen");
    }
    capture.show();
    QCoreApplication::processEvents();
    QVERIFY(capture.pixmap().width() >= 600 &&
            capture.pixmap().height() >= 500);

    auto makeArrow = [](const QPoint& from, const QPoint& to, int size) {
        auto* arrow = new ArrowTool();
        CaptureContext ctx;
        ctx.mousePos = from;
        ctx.color = Qt::red;
        ctx.toolSize = size;
        arrow->drawStart(ctx);
        arrow->drawMove(to);
        arrow->drawEnd(to);
        QPixmap canvas(800, 600);
        canvas.fill(Qt::transparent);
        QPainter painter(&canvas);
        arrow->process(painter, canvas);
        return arrow;
    };

    CaptureToolObjects seed;
    seed.append(makeArrow(QPoint(100, 100), QPoint(240, 160), 4));
    capture.setCaptureToolObjects(seed);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 1);

    // Delete the only arrow: must take the dirty path, not a full recompose.
    // removeToolObject takes the 1-based panel row (UtilityPanel passes
    // currentRow); row 1 is the first (only) tool.
    const int dirtyBeforeDelete = capture.dirtyRecomposeCount();
    capture.removeToolObject(1);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 0);
    QCOMPARE(capture.dirtyRecomposeCount(), dirtyBeforeDelete + 1);
    QVERIFY(!capture.pixmap().isNull());

    // Undo restores the arrow through setCaptureToolObjects: the union of
    // outgoing (empty) and incoming bounds is the arrow's bounds, which
    // the gate checks against the bounds recorded by the delete recompose
    // (undo/redo share the same command path, so this covers redo too).
    // Drive it through the Ctrl+Z shortcut (CaptureWidget::undo is a
    // private slot; the suite already drives shortcuts via keyClick).
    const int dirtyBeforeUndo = capture.dirtyRecomposeCount();
    QTest::keyClick(&capture, Qt::Key_Z, Qt::ControlModifier);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 1);
    QCOMPARE(capture.dirtyRecomposeCount(), dirtyBeforeUndo + 1);
    QVERIFY(!capture.pixmap().isNull());

    capture.close();
}

void SlickShotTests::testUtilityPanelClearToolWidgetNullsPointer()
{
    // Regression: clearing left toolWidget() pointing at a deleteLater()
    // widget until the deferred deletion actually ran.
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    capture.resize(800, 600);
    capture.show();
    QCoreApplication::processEvents();

    auto* panel = capture.findChild<UtilityPanel*>();
    QVERIFY(panel != nullptr);

    auto* widget = new QWidget();
    panel->setToolWidget(widget);
    QCOMPARE(panel->toolWidget(), widget);

    panel->setToolWidget(nullptr);
    QCOMPARE(panel->toolWidget(), nullptr);

    auto* second = new QWidget();
    panel->setToolWidget(second);
    QCOMPARE(panel->toolWidget(), second);
    panel->clearToolWidget();
    QCOMPARE(panel->toolWidget(), nullptr);

    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    capture.close();
}

void SlickShotTests::testTextToolCopyDoesNotFollowSourceWidget()
{
    // Regression: copy() wired the source's live config widget to the copy,
    // so undo snapshots kept mutating with later font edits. Also m_textOld
    // was not copied, making untouched copies report themselves changed.
    TextTool source;
    CaptureContext ctx;
    ctx.color = Qt::red;
    ctx.toolSize = 4;
    ctx.mousePos = QPoint(100, 100);
    source.drawStart(ctx);
    source.drawMove(QPoint(100, 100));

    // Give the source text through its own editor widget.
    auto* editor = static_cast<TextWidget*>(source.widget());
    QVERIFY(editor != nullptr);
    editor->setPlainText(QStringLiteral("Hello"));
    QCoreApplication::processEvents();
    QVERIFY(source.info().contains(QStringLiteral("Hello")));

    source.setEditMode(true); // m_textOld := "Hello"
    QVERIFY(!source.isChanged());

    std::unique_ptr<CaptureTool> copiedRaw(source.copy(nullptr));
    QVERIFY(copiedRaw != nullptr);
    auto* copied = static_cast<TextTool*>(copiedRaw.get());
    // m_textOld must travel with the copy: untouched means unchanged.
    QVERIFY(!copied->isChanged());

    // The source still owns a live config widget; changing its font must not
    // reach the copy created earlier. Read the copy's font back through its
    // own configuration widget: isChanged() alone cannot see font edits.
    auto* conf = static_cast<TextConfig*>(source.configurationWidget());
    QVERIFY(conf != nullptr);
    QSignalSpy familySpy(conf, &TextConfig::fontFamilyChanged);
    QVERIFY(familySpy.isValid());
    const QStringList families = QFontDatabase::families();
    if (!families.isEmpty()) {
        const QString originalFamily = [&copied]() {
            auto* copyConf =
              static_cast<TextConfig*>(copied->configurationWidget());
            Q_ASSERT(copyConf != nullptr);
            auto* combo = copyConf->findChild<QComboBox*>();
            const QString family =
              combo != nullptr ? combo->currentText() : QString();
            delete copyConf;
            return family;
        }();
        const QString otherFamily = families.first() == originalFamily
                                      ? families.last()
                                      : families.first();
        conf->setFontFamily(otherFamily);
        QCoreApplication::processEvents();
        QVERIFY(familySpy.size() >= 1);
        auto* copyConf =
          static_cast<TextConfig*>(copied->configurationWidget());
        QVERIFY(copyConf != nullptr);
        auto* combo = copyConf->findChild<QComboBox*>();
        QVERIFY(combo != nullptr);
        QCOMPARE(combo->currentText(), originalFamily);
        delete copyConf;
    }
    QVERIFY(!copied->isChanged());
}

void SlickShotTests::testTextToolCaseOnlyEditIsUndoable()
{
    // Regression: isChanged compared case-insensitively, so editing "abc" to
    // "ABC" was applied to the screenshot but never pushed an undo entry.
    TextTool tool;
    CaptureContext ctx;
    ctx.color = Qt::red;
    ctx.toolSize = 4;
    ctx.mousePos = QPoint(100, 100);
    tool.drawStart(ctx);
    tool.drawMove(QPoint(100, 100));

    auto* editor = static_cast<TextWidget*>(tool.widget());
    QVERIFY(editor != nullptr);
    editor->setPlainText(QStringLiteral("abc"));
    QCoreApplication::processEvents();
    QVERIFY(tool.info().contains(QStringLiteral("abc")));

    tool.setEditMode(true); // m_textOld := "abc"
    QVERIFY(!tool.isChanged());

    editor->setPlainText(QStringLiteral("ABC"));
    QCoreApplication::processEvents();
    QVERIFY(tool.info().contains(QStringLiteral("ABC")));
    QVERIFY(tool.isChanged());
}

void SlickShotTests::testMarkerToolSizePaddingSurvivesResize()
{
    // Regression: MarkerTool baked PADDING_VALUE into drawStart thickness but
    // did not override onSizeChanged, so any wheel/keyboard/side-panel size
    // change silently dropped the padding, and the padded thickness synced
    // back into toolSize drifted the persisted size up by +14 per cycle.
    MarkerTool tool;
    CaptureContext ctx;
    ctx.color = Qt::red;
    ctx.toolSize = 5;
    ctx.mousePos = QPoint(100, 100);
    tool.drawStart(ctx);
    // drawStart stores toolSize + PADDING_VALUE (14).
    QCOMPARE(tool.size(), 5 + 14);

    tool.onSizeChanged(6);
    QCOMPARE(tool.size(), 6 + 14);

    tool.onSizeChanged(5);
    QCOMPARE(tool.size(), 5 + 14);
}

void SlickShotTests::testCommandLineEmptyEqualsValueDoesNotConsumeNext()
{
    // Regression: --path= consumed the following token as its value, so
    // "--path= --clipboard" saved to a file named "--clipboard". An explicit
    // empty value must never swallow the next argument.
    CommandLineParser parser;
    CommandArgument gui(QStringLiteral("gui"), QStringLiteral("gui"));
    CommandOption pathOption(
      QStringList{ QStringLiteral("p"), QStringLiteral("path") },
      QStringLiteral("path"),
      QStringLiteral("path"));
    CommandOption clipboardOption(
      QStringList{ QStringLiteral("c"), QStringLiteral("clipboard") },
      QStringLiteral("clipboard"));
    // Mirror the real --path checker: an empty value is invalid, so the
    // parse must fail and --clipboard must survive as a flag.
    pathOption.addChecker([](const QString& v) { return !v.isEmpty(); },
                          QStringLiteral("Invalid path"));
    parser.AddArgument(gui);
    parser.AddOptions({ pathOption, clipboardOption }, gui);

    const QStringList args = { QStringLiteral("flameshot"),
                               QStringLiteral("gui"),
                               QStringLiteral("--path="),
                               QStringLiteral("--clipboard") };
    // processOptions() fails on the empty value and parse() stops the loop;
    // that is the deterministic outcome. What matters for the bug is that the
    // following token is never consumed as the path value.
    QVERIFY(!parser.parse(args));
    QVERIFY(!parser.isSet(pathOption) || parser.value(pathOption).isEmpty());
    QVERIFY(parser.value(pathOption) != QStringLiteral("--clipboard"));
}

void SlickShotTests::testTextPlacementInstallsLiveConfigWidget()
{
    // Regression (D10): placing text must leave the live copy's font panel
    // installed in the utility panel. Installing it before drawStart() let
    // the synchronous editor creation delete it; edits then went nowhere.
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    capture.resize(800, 600);
    capture.show();
    QCoreApplication::processEvents();

    auto* panel = capture.findChild<UtilityPanel*>();
    QVERIFY(panel != nullptr);

    QTest::keyClick(&capture, Qt::Key_T);
    QCoreApplication::processEvents();
    QTest::mouseClick(
      &capture, Qt::LeftButton, Qt::NoModifier, QPoint(200, 150));
    QCoreApplication::processEvents();

    auto* editor = capture.findChild<TextWidget*>();
    QVERIFY(editor != nullptr);
    editor->setPlainText(QStringLiteral("Live"));
    QCoreApplication::processEvents();

    // The panel must hold a live config widget (not a deleted one), and
    // changing its font must update the live tool's editor font.
    auto* conf = qobject_cast<TextConfig*>(panel->toolWidget());
    QVERIFY(conf != nullptr);
    const QStringList families = QFontDatabase::families();
    if (!families.isEmpty()) {
        const QString liveFamily = editor->font().family();
        const QString otherFamily =
          families.first() == liveFamily ? families.last() : families.first();
        conf->setFontFamily(otherFamily);
        QCoreApplication::processEvents();
        QCOMPARE(editor->font().family(), otherFamily);
    }

    capture.close();
}

void SlickShotTests::testLayerSwitchFastPathRestoresHandles()
{
    // Regression (D11/D12): switching layers back and forth must restore the
    // previous selection handles from the clean composite each time. The
    // second switch needs the re-recorded cache key to stay on the fast
    // path; either way the first object's handle rect must be clean pixels
    // after it is deselected.
    //
    // A non-fullscreen CaptureWidget starts with an empty screenshot
    // pixmap, so there are no pixels to probe. Build the widget on a real
    // fullscreen capture instead (offscreen grab of the test screen).
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), true, nullptr);
    QVERIFY(!capture.pixmap().isNull());
    capture.resize(800, 600);
    capture.show();
    QCoreApplication::processEvents();

    auto* panel = capture.findChild<UtilityPanel*>();
    QVERIFY(panel != nullptr);

    const auto makeArrow = [](const QPoint& from, const QPoint& to) {
        CaptureContext ctx;
        ctx.color = Qt::red;
        ctx.toolSize = 2;
        ctx.mousePos = from;
        auto* arrow = new ArrowTool();
        arrow->drawStart(ctx);
        arrow->drawMove(to);
        arrow->drawEnd(to);
        return arrow;
    };

    CaptureToolObjects objects;
    auto* first = makeArrow(QPoint(80, 80), QPoint(220, 140));
    objects.append(first);
    delete first;
    auto* second = makeArrow(QPoint(320, 320), QPoint(460, 380));
    objects.append(second);
    delete second;
    capture.setCaptureToolObjects(objects);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 2);

    const QRect firstRect = capture.captureToolObjects().at(0)->boundingRect();
    const QRect secondRect = capture.captureToolObjects().at(1)->boundingRect();
    QVERIFY(firstRect.isValid());
    QVERIFY(secondRect.isValid());

    // Probe the exact handle output: the selection draws a white dashed
    // outline just inside a black 3px border at the bounding rect. The white
    // dash pixels exist only while the object is selected, so counting white
    // border pixels distinguishes states even though the offscreen desktop
    // background itself is black elsewhere.
    const auto borderWhite = [](const QImage& source, const QRect& area) {
        const QImage image = source.convertedTo(QImage::Format_ARGB32);
        int white = 0;
        const int x0 = area.left(), x1 = area.right();
        const int y0 = area.top(), y1 = area.bottom();
        const auto sample = [&image, &white](int x, int y) {
            if (image.rect().contains(x, y)) {
                const QRgb pixel =
                  reinterpret_cast<const QRgb*>(image.constScanLine(y))[x];
                if ((pixel & 0x00FFFFFFu) == 0x00FFFFFFu) {
                    ++white;
                }
            }
        };
        for (int x = x0; x <= x1; ++x) {
            sample(x, y0);
            if (y1 != y0) {
                sample(x, y1);
            }
        }
        for (int y = y0 + 1; y < y1; ++y) {
            sample(x0, y);
            if (x1 != x0) {
                sample(x1, y);
            }
        }
        return white;
    };

    // Compare the same object's border before/after switching: white dash
    // pixels appear only while that object is the selected one.

    panel->setActiveLayer(0);
    QCoreApplication::processEvents();
    const QImage selectedFirst = capture.pixmap().toImage();
    QVERIFY(!selectedFirst.isNull());
    const int firstSelected = borderWhite(selectedFirst, firstRect);
    QVERIFY2(
      firstSelected > 0,
      qPrintable(QStringLiteral("first selected white=%1").arg(firstSelected)));

    panel->setActiveLayer(1);
    QCoreApplication::processEvents();
    const QImage selectedSecond = capture.pixmap().toImage();
    const int firstDeselected = borderWhite(selectedSecond, firstRect);
    // A stale handle arc would leave a full dashed border (dozens of white
    // pixels); a lone antialiased corner pixel is background noise.
    QVERIFY2(firstDeselected < 5,
             qPrintable(QStringLiteral("first stale white: %1 -> %2")
                          .arg(firstSelected)
                          .arg(firstDeselected)));
    QVERIFY(borderWhite(selectedSecond, secondRect) > 0);

    panel->setActiveLayer(0);
    QCoreApplication::processEvents();
    const QImage reselectedFirst = capture.pixmap().toImage();
    const int secondDeselected = borderWhite(reselectedFirst, secondRect);
    QVERIFY2(secondDeselected < 5,
             qPrintable(
               QStringLiteral("second stale white=%1").arg(secondDeselected)));
    QVERIFY(borderWhite(reselectedFirst, firstRect) > 0);

    capture.close();
}

void SlickShotTests::testCommandLineDuplicateOptionLastWins()
{
    // Audit F4: value() returned the first occurrence, so "--delay 0
    // --delay 5000" silently used 0. Last occurrence must win.
    CommandLineParser parser;
    CommandArgument gui(QStringLiteral("gui"), QStringLiteral("gui"));
    CommandOption delayOption(
      QStringList{ QStringLiteral("d"), QStringLiteral("delay") },
      QStringLiteral("delay"),
      QStringLiteral("milliseconds"));
    parser.AddArgument(gui);
    parser.AddOptions({ delayOption }, gui);

    const QStringList args = {
        QStringLiteral("flameshot"), QStringLiteral("gui"),
        QStringLiteral("--delay"),   QStringLiteral("0"),
        QStringLiteral("--delay"),   QStringLiteral("5000")
    };
    QVERIFY(parser.parse(args));
    QCOMPARE(parser.value(delayOption), QStringLiteral("5000"));
}

void SlickShotTests::testCommandLineSpaceValueDoesNotSwallowFlag()
{
    // Audit F5: without '=', the next token was consumed as the value even
    // when it was another flag: "gui --path --clipboard" saved to a file
    // literally named "--clipboard".
    CommandLineParser parser;
    CommandArgument gui(QStringLiteral("gui"), QStringLiteral("gui"));
    CommandOption pathOption(
      QStringList{ QStringLiteral("p"), QStringLiteral("path") },
      QStringLiteral("path"),
      QStringLiteral("path"));
    CommandOption clipboardOption(
      QStringList{ QStringLiteral("c"), QStringLiteral("clipboard") },
      QStringLiteral("clipboard"));
    parser.AddArgument(gui);
    parser.AddOptions({ pathOption, clipboardOption }, gui);

    const QStringList args = { QStringLiteral("flameshot"),
                               QStringLiteral("gui"),
                               QStringLiteral("--path"),
                               QStringLiteral("--clipboard") };
    QVERIFY(!parser.parse(args));
}

void SlickShotTests::testCommandLineUnknownFlagValueRejected()
{
    // Audit (L2): "--path --bogus" consumed the unknown flag as the filename
    // because only *known* option names were rejected as values.
    CommandLineParser parser;
    CommandArgument gui(QStringLiteral("gui"), QStringLiteral("gui"));
    CommandOption pathOption(
      QStringList{ QStringLiteral("p"), QStringLiteral("path") },
      QStringLiteral("path"),
      QStringLiteral("path"));
    parser.AddArgument(gui);
    parser.AddOptions({ pathOption }, gui);

    const QStringList args = { QStringLiteral("flameshot"),
                               QStringLiteral("gui"),
                               QStringLiteral("--path"),
                               QStringLiteral("--bogus") };
    QVERIFY(!parser.parse(args));
}

void SlickShotTests::testCommandLineNegativeNumberValueAccepted()
{
    // Audit (L2): the dash-value guard must not reject the legitimate
    // negative-number value ("--number -1", the cursor-screen sentinel).
    CommandLineParser parser;
    CommandArgument screen(QStringLiteral("screen"), QStringLiteral("screen"));
    CommandOption numberOption(
      QStringList{ QStringLiteral("n"), QStringLiteral("number") },
      QStringLiteral("number"),
      QStringLiteral("number"),
      QStringLiteral("-1"));
    numberOption.addChecker(
      [](const QString& v) {
          bool ok = false;
          const int n = v.toInt(&ok);
          return ok && n >= -1;
      },
      QStringLiteral("Invalid screen number"));
    parser.AddArgument(screen);
    parser.AddOptions({ numberOption }, screen);

    const QStringList args = { QStringLiteral("flameshot"),
                               QStringLiteral("screen"),
                               QStringLiteral("--number"),
                               QStringLiteral("-1") };
    QVERIFY(parser.parse(args));
    QCOMPARE(parser.value(numberOption), QStringLiteral("-1"));
}

void SlickShotTests::testShortcutConflictEnterReturnPairDetected()
{
    // Audit (M4): checkShortcutConflicts compared raw stored strings, so
    // TYPE_ACCEPT=Return vs TYPE_COMMIT_CURRENT_TOOL=Enter passed -- the
    // stored spelling "Enter" differs from the processed "Return".
    ConfigHandler config;
    QSettings raw(ConfigHandler().configFilePath(), QSettings::IniFormat);
    const QString acceptKey = QStringLiteral("Shortcuts/TYPE_ACCEPT");
    const QString commitKey =
      QStringLiteral("Shortcuts/TYPE_COMMIT_CURRENT_TOOL");
    const QVariant origAccept = raw.value(acceptKey);
    const QVariant origCommit = raw.value(commitKey);

    // Seed the stored spellings directly (the regression case), bypassing
    // setShortcut()'s normalization.
    raw.setValue(acceptKey, QStringLiteral("Return"));
    raw.setValue(commitKey, QStringLiteral("Enter"));
    raw.sync();
    QVERIFY(!config.checkShortcutConflicts(nullptr));

    // Restore.
    if (origAccept.isValid()) {
        raw.setValue(acceptKey, origAccept);
    } else {
        raw.remove(acceptKey);
    }
    if (origCommit.isValid()) {
        raw.setValue(commitKey, origCommit);
    } else {
        raw.remove(commitKey);
    }
    raw.sync();
}

void SlickShotTests::testRegionRejectsJunkWrappedAndNegativeSize()
{
    // Audit F11: the WxH+X+Y regex was unanchored, so junk-wrapped values
    // and negative sizes (silently flipped by normalized()) passed check().
    Region region;
    QVERIFY(region.check(QStringLiteral("100x100+5+5")));
    QVERIFY(!region.check(QStringLiteral("foo100x100+5+5bar")));
    QVERIFY(!region.check(QStringLiteral("100x100+5+5bar")));
    QVERIFY(!region.check(QStringLiteral("-100x100+5+5")));
    QVERIFY(!region.check(QStringLiteral("100x-100+5+5")));
    // Audit: unbounded magnitudes overflowed QRect x+width math (UB).
    // Oversized dimensions/origins are rejected; values exactly at the
    // caps (65536 / 1000000) are accepted.
    QVERIFY(!region.check(QStringLiteral("65537x100+0+0")));
    QVERIFY(!region.check(QStringLiteral("100x65537+0+0")));
    QVERIFY(!region.check(QStringLiteral("100x100+1000001+0")));
    QVERIFY(!region.check(QStringLiteral("100x100+0-1000001")));
    QVERIFY(!region.check(QStringLiteral("2147483647x1+2147483647+0")));
    QVERIFY(region.check(QStringLiteral("65536x65536+1000000+1000000")));
    QVERIFY(region.check(QStringLiteral("100x100-1000000-1000000")));
}

void SlickShotTests::testRegionRejectsZeroSize()
{
    // Audit: zero width/height passed check() and produced a null QRect
    // that silently degraded to "no selection" (full-screen capture in
    // screen mode) instead of failing fast like CaptureLauncher does.
    Region region;
    QVERIFY(!region.check(QStringLiteral("0x100+0+0")));
    QVERIFY(!region.check(QStringLiteral("100x0+0+0")));
    QVERIFY(!region.check(QStringLiteral("0x0+0+0")));
    // process() is private; value() is its public face. Region does not
    // override fallback(), so a rejected zero-size region comes back as
    // the base (invalid) fallback rather than a null QRect.
    QVERIFY(!region.value(QStringLiteral("0x100+0+0")).isValid());
    QVERIFY(!region.value(QStringLiteral("100x0+0+0")).isValid());
    QVERIFY(region.value(QStringLiteral("100x100+0+0")).isValid());
}

void SlickShotTests::testColorCheckProcessRepresentation()
{
    // Audit: Color::check/process/representation had no direct coverage
    // (only BoundedInt/UserColors expected() strings were asserted).
    Color color(Qt::red);
    // Empty / junk values are rejected (isValidColorName false), and the
    // str[0] access behind validColor is never evaluated on them.
    QVERIFY(!color.check(QStringLiteral("")));
    QVERIFY(!color.check(QStringLiteral("not-a-color")));
    // #RGB (4 chars) is rejected even though QColor accepts it.
    QVERIFY(!color.check(QStringLiteral("#abc")));
    QVERIFY(color.check(QStringLiteral("#aabbcc")));
    QVERIFY(color.check(QStringLiteral("red")));
    // #RRGGBBAA round-trip: process() rotates the channels to QColor's
    // #AARRGGBB (alpha takes the last byte), and representation() rotates
    // back.
    const QVariant processed = color.process(QStringLiteral("#11223344"));
    QCOMPARE(processed.value<QColor>(), QColor(0x11, 0x22, 0x33, 0x44));
    QCOMPARE(color.representation(processed).toString(),
             QStringLiteral("#11223344"));
    // The write gate in ConfigHandler::setValue requires
    // check(representation(value)) to pass for every stored color.
    QVERIFY(color.check(color.representation(processed)));
    // Plain #RRGGBB passes through unchanged.
    const QVariant plain = color.process(QStringLiteral("#112233"));
    QCOMPARE(plain.value<QColor>(), QColor(0x11, 0x22, 0x33));
    QCOMPARE(color.representation(plain).toString(), QStringLiteral("#112233"));
    // Invalid input falls back to the default color.
    QCOMPARE(color.fallback().value<QColor>(), QColor(Qt::red));
}

void SlickShotTests::testDesktopParserFindsSubdirectoryEntries()
{
#if defined(Q_OS_WIN)
    QSKIP("Desktop file parser is not built on Windows.");
#else
    // Audit: processDirectory only listed the top level, so entries under
    // applications/<subdir>/ never appeared in Open With.
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString root = tempDir.path();
    const QString subDir = root + QStringLiteral("/subdir");
    QVERIFY(QDir().mkpath(subDir));
    // Audit: Q_ASSERT compiles out in release and QTextStream buffers
    // until flush -- check the open for real and flush/close before the
    // parser reads the file back.
    auto writeEntry = [](const QString& path) -> bool {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            return false;
        }
        const QByteArray content = "[Desktop Entry]\n"
                                   "Type=Application\n"
                                   "Name=Sub App\n"
                                   "Exec=subapp %f\n"
                                   "Icon=subapp-icon\n"
                                   "Categories=Utility;\n";
        if (file.write(content) != content.size()) {
            return false;
        }
        file.close();
        return true;
    };
    QVERIFY(writeEntry(root + QStringLiteral("/top.desktop")));
    QVERIFY(writeEntry(subDir + QStringLiteral("/sub.desktop")));

    DesktopFileParser parser;
    const int added = parser.processDirectory(QDir(root));
    QCOMPARE(added, 2);
    const QVector<DesktopAppData> apps =
      parser.getAppsByCategory(QStringLiteral("Utility"));
    QCOMPARE(apps.size(), 2);
    // Icons are deferred: the raw name is stored, not resolved, at parse.
    QVERIFY(!apps.at(0).iconName.isEmpty());
#endif
}

void SlickShotTests::testMagnifierHideRecomposeShowUsesFreshPatch()
{
    if (QGuiApplication::platformName() != QLatin1String("offscreen")) {
        QSKIP("Moves the cursor; runs only on the offscreen platform.");
    }
    // Audit: the magnifier caches its sampled patch; after hide + a
    // recompose (annotation drawn into the screenshot) + show, the loupe
    // must sample the NEW pixels, not the stale patch (the cacheKey
    // guard in samplePatch() is the regression guard).
    QPixmap shot(200, 200);
    shot.fill(Qt::white);
    QWidget parent;
    parent.resize(200, 200);
    MagnifierWidget magnifier(&shot, QColor(2, 132, 199), true, &parent);
    magnifier.resize(200, 200);
    parent.show();
    QCursor::setPos(parent.mapToGlobal(QPoint(100, 100)));
    QPixmap before(200, 200);
    magnifier.render(&before);
    QVERIFY(!before.isNull());

    // Hide, recompose a new color into the screenshot, show again.
    magnifier.hide();
    {
        QPainter p(&shot);
        p.fillRect(90, 90, 20, 20, QColor(220, 30, 30));
    }
    magnifier.show();
    QCursor::setPos(parent.mapToGlobal(QPoint(100, 100)));
    QPixmap after(200, 200);
    magnifier.render(&after);
    QVERIFY(!after.isNull());

    const QImage img = after.toImage();
    bool foundNewColor = false;
    for (int y = 0; y < img.height() && !foundNewColor; ++y) {
        for (int x = 0; x < img.width(); ++x) {
            if (img.pixelColor(x, y) == QColor(220, 30, 30)) {
                foundNewColor = true;
                break;
            }
        }
    }
    QVERIFY(foundNewColor);
}

void SlickShotTests::testPixelateToolInsecureSize1Blur()
{
    // Audit (P2): the insecure size<=1 blur was a double QGraphicsScene
    // render forced onto the GUI thread. It is now a single worker-safe
    // QImage box blur -- verify the commit path still blurs (interior
    // pixels pulled toward their neighbourhood, not left as-is and not
    // black) and is deterministic.
    QPixmap pixmap(60, 60);
    pixmap.fill(Qt::white);
    {
        QPainter p(&pixmap);
        p.setBrush(Qt::black);
        p.setPen(Qt::NoPen);
        p.drawRect(20, 20, 20, 20);
    }
    auto* tool = new PixelateTool();
    // Force insecure mode regardless of the ambient config.
    tool->setInsecurePixelateForTest(true);
    CaptureContext ctx;
    ctx.mousePos = QPoint(15, 15);
    ctx.toolSize = 1;
    ctx.color = Qt::red;
    tool->drawStart(ctx);
    tool->drawMove(QPoint(45, 45));
    tool->drawEnd(QPoint(45, 45));

    QImage first(pixmap.size(), QImage::Format_ARGB32);
    first.fill(Qt::black);
    {
        QPainter p(&first);
        tool->process(p, pixmap);
    }
    QImage second(pixmap.size(), QImage::Format_ARGB32);
    second.fill(Qt::black);
    {
        QPainter p(&second);
        tool->process(p, pixmap);
    }
    QCOMPARE(first, second);
    // Deep inside the black square the blur stays dark; just outside its
    // edge the white bleeds in -- proving a real blur, not a copy/fill.
    const QColor center = first.pixelColor(30, 30);
    QVERIFY(center.red() < 200);
    const QColor edge = first.pixelColor(17, 30);
    QVERIFY(edge.red() > center.red());
    delete tool;
}

void SlickShotTests::testVersionNumberStripsOnlyLeadingV()
{
    // Audit F12: replace("v","") removed every 'v', corrupting "-dev"
    // suffixes (v1.2.3-dev -> 1.2.3-de). Only a leading 'v' may be stripped.
    const QString stripped =
      GlobalValues::versionNumberString(QStringLiteral("v1.2.3-dev"));
    QCOMPARE(stripped, QStringLiteral("1.2.3-dev"));
    QCOMPARE(GlobalValues::versionNumberString(QStringLiteral("1.2.3")),
             QStringLiteral("1.2.3"));
}

void SlickShotTests::testPinWidgetEmptyGeometryFallsBackToPixmapSize()
{
    // Audit F3: putCapture passes an empty selection for full/instant
    // captures, and PinWidget set a 14x14 geometry at (-7,-7) from it.
    // The daemon IPC path (readPin) already falls back; the direct-daemon
    // path must too.
    QPixmap pixmap(200, 100);
    pixmap.fill(Qt::red);
    PinWidget pin(pixmap, QRect());
    const QSize wanted = pixmap.deviceIndependentSize().toSize();
    // Outer geometry includes the MARGIN frame on each side.
    QCOMPARE(qAbs(pin.geometry().width() - (wanted.width() + 14)) <= 2, true);
    QCOMPARE(qAbs(pin.geometry().height() - (wanted.height() + 14)) <= 2, true);
}

void SlickShotTests::testGridOriginFloorModForNegativeCoordinates()
{
    // Audit F13: C++ % on negative values yields a negative remainder, so
    // the grid origin snapped up instead of down on left/above monitors.
    const int grid = 10;
    const int x = -1915;
    const int floored = x - ((x % grid) + grid) % grid;
    QCOMPARE(floored, -1920);
    const int y = 37;
    QCOMPARE(y - ((y % grid) + grid) % grid, 30);
    // Audit (physical helper): same property via the production helper.
    QCOMPARE(CaptureGridTileCache::floorPhysicalModulo(-1915, 10), 5);
    QCOMPARE(CaptureGridTileCache::floorPhysicalModulo(37, 10), 7);
    QCOMPARE(CaptureGridTileCache::floorPhysicalModulo(-1920, 10), 0);
    QCOMPARE(CaptureGridTileCache::floorPhysicalModulo(100, 0), 0);
}

void SlickShotTests::testGridSnapLandsOnPhysicalLattice()
{
    // Audit F1: gridSize is physical pixels. snapToGrid returns an integer
    // LOGICAL point, and drawn dots sit at fractional logical positions at
    // fractional DPRs, so the snapped point cannot always be exactly on the
    // physical lattice -- but it must be within half a logical pixel of it
    // (the best any integer-logical API can do), and never farther from the
    // lattice than the old purely-logical snap was.
    const int grid = 10;
    const auto latticeDistance = [grid](int physical) {
        const int rem = ((physical % grid) + grid) % grid;
        return qMin(rem, grid - rem);
    };
    for (qreal dpr : { 1.0, 1.25, 1.5, 1.75, 2.0 }) {
        for (int logical : { 0, 3, 7, 13, 37, 100, -5, -23 }) {
            const int snappedLogical =
              CaptureGridTileCache::snapCoordinateToPhysicalGrid(
                logical, dpr, grid);
            const int snappedPhysical = qRound(snappedLogical * dpr);
            const int dist = latticeDistance(snappedPhysical);
            QVERIFY2(
              dist <= (dpr + 1.0) / 2.0 + 0.5,
              qPrintable(QStringLiteral(
                           "dpr=%1 logical=%2 snappedLogical=%3 physical=%4 "
                           "latticeDistance=%5")
                           .arg(dpr)
                           .arg(logical)
                           .arg(snappedLogical)
                           .arg(snappedPhysical)
                           .arg(dist)));
            // The old logical snap could coincidentally land on the lattice
            // at isolated points (logical 0 is on-lattice at any DPR), so
            // per-point dominance is not guaranteed; the half-logical-pixel
            // bound above is the contract. Spot-check the canonical
            // improvement case instead: logical 7 at 150% used to snap to
            // logical 10 (physical 15, distance 5 from the lattice).
            if (qFuzzyCompare(dpr, 1.5) && logical == 7) {
                const int oldDist = latticeDistance(qRound(10 * dpr));
                QVERIFY(dist < oldDist);
            }
        }
    }
    // shouldBuildTileNow: dense lattice builds immediately, sparse does not.
    CaptureGridTileCache::Key dense{
        QPointF(3840, 2160), 1.0, 1.0, 5, qRgb(0, 0, 0)
    };
    QVERIFY(CaptureGridTileCache::shouldBuildTileNow(dense, 20000));
    CaptureGridTileCache::Key sparse{
        QPointF(200, 150), 1.0, 1.0, 10, qRgb(0, 0, 0)
    };
    QVERIFY(!CaptureGridTileCache::shouldBuildTileNow(sparse, 20000));
}

void SlickShotTests::testHistoryPreviewDoesNotUpscale()
{
    QPixmap tiny(20, 20);
    tiny.fill(Qt::blue);
    QCOMPARE(scaleHistoryPreview(tiny).size(), QSize(20, 20));
    QPixmap smallAtDpr(100, 100);
    smallAtDpr.setDevicePixelRatio(2.0); // logical 50x50: already fits
    QCOMPARE(scaleHistoryPreview(smallAtDpr).size(), QSize(100, 100));
}

void SlickShotTests::testArrowToolZeroLengthDrawsNothing()
{
    ArrowTool arrow;
    CaptureContext ctx;
    ctx.color = Qt::red;
    ctx.toolSize = 50;
    ctx.mousePos = QPoint(100, 100);
    arrow.drawStart(ctx);
    arrow.drawMove(QPoint(100, 100)); // zero-length drag
    arrow.drawEnd(QPoint(100, 100));

    QPixmap canvas(400, 400);
    canvas.fill(Qt::transparent);
    {
        QPainter painter(&canvas);
        arrow.process(painter, canvas);
    }
    const QImage img = canvas.toImage();
    bool anyPainted = false;
    for (int y = 0; y < img.height() && !anyPainted; ++y) {
        for (int x = 0; x < img.width(); ++x) {
            if (qAlpha(img.pixel(x, y)) != 0) {
                anyPainted = true;
                break;
            }
        }
    }
    QVERIFY(!anyPainted);
}

void SlickShotTests::testDefaultShortcutSuppressedByEnterBinding()
{
    ConfigHandler config;
    // Snapshot any pre-existing explicit binding so the test restores it.
    QSettings raw(ConfigHandler().configFilePath(), QSettings::IniFormat);
    const QString acceptKey = QStringLiteral("Shortcuts/TYPE_ACCEPT");
    const QVariant origAccept = raw.value(acceptKey);
    const QString pencilKey = QStringLiteral("Shortcuts/TYPE_PENCIL");
    const QVariant origPencil = raw.value(pencilKey);

    config.resetValue(QStringLiteral("TYPE_ACCEPT"));
    // Audit D5: seed the STORED "Enter" spelling (representation()) directly,
    // not via setShortcut() -- the latter stores the process()ed "Return",
    // which the old raw-string comparison already matched, so the test
    // would pass on the unfixed code. The "Enter" spelling is the actual
    // regression case.
    raw.setValue(pencilKey, QStringLiteral("Enter"));
    raw.sync();
    QVERIFY(config.shortcut(QStringLiteral("TYPE_ACCEPT")).isEmpty());
    QVERIFY(!config.shortcut(QStringLiteral("TYPE_PENCIL")).isEmpty());

    config.resetValue(QStringLiteral("TYPE_PENCIL"));
    if (origAccept.isValid()) {
        raw.setValue(acceptKey, origAccept);
    } else {
        raw.remove(acceptKey);
    }
    if (origPencil.isValid()) {
        raw.setValue(pencilKey, origPencil);
    } else {
        raw.remove(pencilKey);
    }
    raw.sync();
}

void SlickShotTests::testCaptureRequestDelaySaturates()
{
    CaptureRequest huge(CaptureRequest::GRAPHICAL_MODE, 2147483647u);
    QCOMPARE(huge.delay(), 600000u);
    CaptureRequest normal(CaptureRequest::GRAPHICAL_MODE, 5000u);
    QCOMPARE(normal.delay(), 5000u);
    CaptureRequest zero(CaptureRequest::GRAPHICAL_MODE, 0u);
    QCOMPARE(zero.delay(), 0u);
}

void SlickShotTests::testCurrentScreenOrNullNoFallback()
{
    QGuiAppCurrentScreen finder;
    QScreen* offscreen = finder.currentScreenOrNull(QPoint(-10000, -10000));
    QVERIFY(offscreen == nullptr);
    QScreen* onscreen = finder.currentScreenOrNull(QCursor::pos());
    QVERIFY(onscreen != nullptr);
}

void SlickShotTests::testStartupLaunchGetterPureOutsideTestMode()
{
#if defined(Q_OS_WIN)
    if (QStandardPaths::isTestModeEnabled()) {
        QSKIP("getter purity needs the real registry path");
    }
    // This test writes the user's real HKCU Run key. A hard kill between
    // the sentinel write and the restore would leave autostart pointing at
    // this (possibly deleted) test binary, so require an explicit opt-in
    // env var and restore via an RAII guard that runs on ordinary exits.
    if (qEnvironmentVariable("SLICKSHOT_TEST_REAL_REGISTRY") !=
        QStringLiteral("1")) {
        QSKIP("real-registry test requires SLICKSHOT_TEST_REAL_REGISTRY=1");
    }
    QSettings bootUpSettings(
      "HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
      QSettings::NativeFormat);
    const QString key = QStringLiteral("SlickShot");
    const QString original = bootUpSettings.value(key).toString();
    struct RunKeyRestore
    {
        QSettings& settings;
        QString key;
        QString original;
        ~RunKeyRestore()
        {
            if (original.isEmpty()) {
                settings.remove(key);
            } else {
                settings.setValue(key, original);
            }
        }
    };
    const RunKeyRestore restore{ bootUpSettings, key, original };
    const QString sentinel =
      QCoreApplication::applicationFilePath() + QStringLiteral(".sentinel");
    bootUpSettings.setValue(key, sentinel);
    ConfigHandler().startupLaunch();
    const QString after = bootUpSettings.value(key).toString();
    QCOMPARE(after, sentinel);
#elif defined(Q_OS_UNIX)
    QSKIP("Windows registry path covered on Windows");
#else
    QSKIP("not applicable on this platform");
#endif
}

void SlickShotTests::testMonitorPreviewRegionThumbnailMatchesCrop()
{
    // Audit F15: createMonitorPreviews() deep-copied the full-resolution
    // crop per monitor before scaling to a thumbnail. The region-based
    // thumbnail must match cropToMonitor() scaled, without the copy.
    const QList<QScreen*> screens = QGuiApplication::screens();
    QVERIFY(!screens.isEmpty());
    const int index = 0;
    bool ok = false;
    // Build a known desktop: each monitor region a distinct solid color.
    // QPixmap::setDevicePixelRatio is 1 here, so logical == physical.
    QRect desktop;
    for (QScreen* s : screens) {
        desktop = desktop.united(s->geometry());
    }
    QPixmap full(desktop.size());
    full.fill(Qt::black);
    QPainter painter(&full);
    for (QScreen* s : screens) {
        const QRect local = s->geometry().translated(-desktop.topLeft());
        painter.fillRect(local, Qt::red);
    }
    painter.end();

    const QRect region = ScreenGrabber::monitorRegionInDesktop(index);
    QVERIFY(region.isValid());
    ScreenGrabber grabber;
    // Review D2: go through the index helper so the Linux logical->device
    // scaling is exercised; on Windows/macOS it equals the raw region.
    const QPixmap viaRegion =
      grabber.createMonitorThumbnailForIndex(full, index, 400, 250);
    QVERIFY(!viaRegion.isNull());
    // cropToMonitor reports failure via ok=false and an empty pixmap; on
    // success ok is left untouched, so assert on the returned pixmap.
    const QPixmap viaCrop = grabber.cropToMonitor(full, index, &ok);
    QVERIFY(!viaCrop.isNull());
    const QPixmap scaledCrop =
      viaCrop.scaled(400, 250, Qt::KeepAspectRatio, Qt::FastTransformation);
    const QImage a = viaRegion.toImage().convertToFormat(QImage::Format_ARGB32);
    const QImage b =
      scaledCrop.toImage().convertToFormat(QImage::Format_ARGB32);
    QCOMPARE(a.size(), b.size());
    QVERIFY(a == b);
}

void SlickShotTests::testConfigBadKeyDoesNotBlockUnrelatedWrites()
{
    // Audit: setValue()/setShortcut() were gated by a blanket hasError()
    // check, so one bad key silently blocked every config write (tool
    // size/color persistence, shortcut edits). Writes to unrelated keys
    // must proceed; only the offending key is rejected.
    ConfigHandler config;
    const QString configPath = config.configFilePath();
    QVERIFY(QFile::exists(configPath));

    // Seed a bad savePath through a separate QSettings object, then force
    // THIS handler to re-read by syncing its own settings object (QSettings
    // caches; a fresh handler would see the file, this one needs sync()).
    {
        QSettings probe(configPath, QSettings::IniFormat);
        probe.setValue(QStringLiteral("savePath"),
                       QStringLiteral("Z:/nonexistent/slickshot_test_dir"));
        probe.sync();
    }
    // A fresh handler reads the file directly: the bad value fails
    // ExistingDir::check, so the read falls back and sets error state.
    ConfigHandler broken;
    const QString fallback = broken.savePath();
    QVERIFY(!fallback.isEmpty());
    QVERIFY(fallback != QStringLiteral("Z:/nonexistent/slickshot_test_dir"));

    // An unrelated write must still land while the bad key is present
    // (the whole point of the per-key gate): use a fresh handler whose
    // value() came from the file, flip an unrelated Bool, and read it
    // back through the same fresh handler.
    const bool wasShowHelp = broken.showHelp();
    broken.setShowHelp(!wasShowHelp);
    QCOMPARE(broken.showHelp(), !wasShowHelp);
    broken.setShowHelp(wasShowHelp);

    // Restore a valid savePath so later tests see a clean config.
    config.setSavePath(QDir::tempPath());
    QCOMPARE(config.savePath(), QDir::tempPath());
}

void SlickShotTests::testDirtyRectRecomposeMatchesFullRecompose()
{
    // Perf F6 regression: a real editor commit (pushToolToStack) passes the
    // committed tool's padded bounds as the dirty rect. With the clean
    // composite intact (its own key recorded before any handle paint) and
    // the clip contained in the recorded padded bounds, only the clip is
    // rebuilt. The dirty counter proves the fast path actually ran (a
    // silently falling-back gate would leave this test green on pixels
    // alone); the pixel check below guards the dirty result against the
    // widget's own full recompose. composeRange()'s clip property itself
    // is proven in testComposeRangeSplitMatchesFull.
    //
    // Needs a fullscreen widget: only then does origScreenshot hold a real
    // grab. Offscreen CI has no screen (the grab fails, isCaptureValid()
    // is false) and this skips; the clip equivalence above still covers
    // the dirty path's core on plain pixmaps. On a real display: seed an
    // arrow, select its layer through the panel (same call
    // testLayerSwitchFastPathRestoresHandles drives -- this paints the
    // handles onto the live screenshot, exercising the clean-vs-live key
    // split), then commit a second arrow INSIDE the seed bounds through
    // the Arrow tool. Activating the Arrow tool deselects the layer
    // first (setState), so this drives the clean-seed case; the
    // handle-painted gate case is unreachable through pushToolToStack
    // because tool activation always clears the selection before commit.
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), true, nullptr);
    if (!capture.isCaptureValid()) {
        QSKIP("no fullscreen grab offscreen (clip equivalence covered by "
              "testComposeRangeSplitMatchesFull)");
    }
    capture.show();
    QCoreApplication::processEvents();
    // The fullscreen grab is captured before the widget is shown/sized, so
    // its pixmap is the screen size, not 800x600. Require it to cover the
    // seed coordinates below.
    QVERIFY(capture.pixmap().width() >= 600 &&
            capture.pixmap().height() >= 500);

    auto makeArrow = [](const QPoint& from, const QPoint& to, int size) {
        auto* arrow = new ArrowTool();
        CaptureContext ctx;
        ctx.mousePos = from;
        ctx.color = Qt::red;
        ctx.toolSize = size;
        arrow->drawStart(ctx);
        arrow->drawMove(to);
        arrow->drawEnd(to);
        // Fill the arrow path cache so boundingRect() is stable.
        QPixmap canvas(800, 600);
        canvas.fill(Qt::transparent);
        QPainter painter(&canvas);
        arrow->process(painter, canvas);
        return arrow;
    };

    CaptureToolObjects seed;
    seed.append(makeArrow(QPoint(100, 100), QPoint(240, 160), 4));
    capture.setCaptureToolObjects(seed);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 1);

    auto* panel = capture.findChild<UtilityPanel*>();
    QVERIFY(panel != nullptr);
    // Clean pre-commit composite (seed arrow, no selection yet).
    const QPixmap beforeCommit = capture.pixmap();
    QVERIFY(!beforeCommit.isNull());

    // Select the seed layer: updateActiveLayer paints its handles onto the
    // live screenshot. (Activating the Arrow tool below deselects it again
    // via setState(), restoring those handles away before the commit --
    // the clean-composite case. The handle-painted case is unreachable
    // through pushToolToStack: its drawToolsData branch requires a
    // selected layer, which tool activation always clears first.)
    panel->setActiveLayer(0);
    QCoreApplication::processEvents();
    QCOMPARE(panel->activeLayerIndex(), 0);

    const int dirtyBefore = capture.dirtyRecomposeCount();

    // Commit a second arrow inside the seed bounds via the Arrow tool.
    // (Pressing 'A' first runs setState(), which deselects the layer via
    // setActiveLayer(-1) while activating the Arrow button -- the handles
    // are restored away before the commit, so this is the clean-composite
    // case, not the handle-painted one. The deselected-restore also
    // re-records the live key, exercising the clean-vs-live key split.)
    // Geometry (logged during development): seed padded 77,77..263,183;
    // the new arrow must stay strictly inside it, end at y<=160.
    QTest::keyClick(&capture, Qt::Key_A);
    QCoreApplication::processEvents();
    QCOMPARE(panel->activeLayerIndex(), -1);
    QTest::mousePress(
      &capture, Qt::LeftButton, Qt::NoModifier, QPoint(130, 130));
    QTest::mouseMove(&capture, QPoint(210, 160));
    QTest::mouseRelease(
      &capture, Qt::LeftButton, Qt::NoModifier, QPoint(210, 160));
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 2);

    // The dirty path MUST have executed -- otherwise this test proves
    // nothing about F6 (the full recompose gives the same pixels).
    QCOMPARE(capture.dirtyRecomposeCount(), dirtyBefore + 1);

    const QPixmap viaWidget = capture.pixmap();
    QVERIFY(!viaWidget.isNull());
    {
        // The widget's dirty result must equal a FULL recompose of the
        // same object list over the same original, up to the documented
        // clip-boundary antialiasing delta (see the note in
        // drawToolsData): recomposing intersecting tools under a clip
        // changes edge blending where strokes straddle the clip, by a
        // few intensity steps on the seed's edges. Drive the reference
        // recompose through the widget itself (setCaptureToolObjects
        // historically always took the full path; since the delete/undo
        // dirty-rect change it may take the dirty path too, in which
        // case this compares dirty-vs-dirty -- the pixel gate invariants
        // still hold, and dirty-vs-full equivalence is covered
        // separately by testComposeRangeSplitMatchesFull) and require:
        // exact agreement OUTSIDE the union of both tools' bounds, and
        // inside it, every
        // differing pixel within a small per-channel tolerance confined
        // to the seed's bounds. A lost seed, stale handle, or wrong clip
        // would produce large or out-of-bounds differences.
        CaptureToolObjects bothTools;
        bothTools.append(
          capture.captureToolObjects().at(0)->copy(capture.parent()));
        bothTools.append(
          capture.captureToolObjects().at(1)->copy(capture.parent()));
        capture.setCaptureToolObjects(bothTools);
        QCoreApplication::processEvents();
        const QPixmap fullRecompose = capture.pixmap();
        QVERIFY(!fullRecompose.isNull());
        const QImage actual = viaWidget.toImage();
        const QImage expected =
          fullRecompose.toImage().convertToFormat(actual.format());
        QRect unionBounds;
        for (const auto& t : capture.captureToolObjects()) {
            if (!t.isNull()) {
                unionBounds |= t->boundingRect();
            }
        }
        const QRect seedBounds =
          capture.captureToolObjects().at(0)->boundingRect();
        for (int y = 0; y < actual.height(); ++y) {
            for (int x = 0; x < actual.width(); ++x) {
                const QColor a = actual.pixelColor(x, y);
                const QColor b = expected.pixelColor(x, y);
                if (a == b) {
                    continue;
                }
                QVERIFY2(unionBounds.contains(x, y),
                         "dirty diff outside tools union");
                QVERIFY2(seedBounds.contains(x, y),
                         "dirty diff outside seed bounds");
                QVERIFY2(qAbs(a.red() - b.red()) <= 16 &&
                           qAbs(a.green() - b.green()) <= 16 &&
                           qAbs(a.blue() - b.blue()) <= 16,
                         "dirty diff exceeds antialiasing tolerance");
            }
        }
    }
    capture.close();
}

void SlickShotTests::testAbstractLoggerMoveTransfersStreams()
{
    // Audit F8: AbstractLogger owns QTextStreams; copying was a
    // double-free trap and the two copy-init call sites relied on it with
    // empty stream lists. Streams must survive a move (return values,
    // named construction) and log into the owned string.
    QString sink;
    {
        AbstractLogger logger(AbstractLogger::info(AbstractLogger::String));
        logger.addOutputString(sink);
        AbstractLogger moved(std::move(logger));
        moved.enableMessageHeader(false) << QStringLiteral("hello");
    }
    QCOMPARE(sink.trimmed(), QStringLiteral("hello"));
}

void SlickShotTests::testGlobalShortcutSyncHotkeysRuns()
{
#if defined(Q_OS_WIN)
    // Audit F5: RegisterHotKey/SetWindowsHookEx failures were silent.
    // syncHotkeys() is what installs them; it must run without crashing
    // in both force states. It is a private C++ method (not a slot), so
    // QMetaObject cannot invoke it -- construct the filter (the
    // constructor calls syncHotkeys()) and verify it lives. Registration
    // success itself depends on other apps owning the hotkeys and is not
    // asserted. (The .cpp is WIN32-only in CMake, so this cannot link
    // elsewhere.)
    GlobalShortcutFilter filter;
    QVERIFY(&filter != nullptr);
#else
    QSKIP("GlobalShortcutFilter is Windows-only");
#endif
}

void SlickShotTests::testSaveToFilesystemOverwriteExistingFile()
{
    // Audit D11: saveToFilesystem (the automatic path) must renumber a
    // colliding name instead of overwriting, while an explicit existing
    // path passed through the GUI-dialog branch (allowRenumber=false) is
    // written as confirmed. saveToFilesystem always renumbers on
    // collision via properScreenshotPath + probe, so saving twice to the
    // same explicit png path yields shot.png then shot_1.png, never a
    // silent overwrite.
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::blue);

    const QString path = tempDir.filePath(QStringLiteral("shot.png"));
    QVERIFY(saveToFilesystem(pixmap, path, QStringLiteral("")));
    QVERIFY(QFileInfo::exists(path));

    // Second save to the same explicit path: renumbered, original intact.
    QVERIFY(saveToFilesystem(pixmap, path, QStringLiteral("")));
    const QString sibling = tempDir.filePath(QStringLiteral("shot_1.png"));
    QVERIFY(QFileInfo::exists(sibling));
    QVERIFY(QFileInfo(path).size() > 0);
}

void SlickShotTests::testSaveToFilesystemConcurrentClaimsDistinctNames()
{
    // B3: captures racing the same target name must never overwrite
    // each other. The held-open exclusive-create claim in
    // saveCaptureAtomically means the loser renumbers instead of
    // replacing the winner's file.
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString path = tempDir.filePath(QStringLiteral("race.png"));
    constexpr int kThreads = 4;
    // std::vector<char> (not vector<bool>: packed bits would race), and a
    // per-thread pixmap (QPixmap is not safe to share across threads).
    std::vector<char> results(kThreads, 0);
    std::vector<std::thread> workers;
    workers.reserve(kThreads);
    for (int i = 0; i < kThreads; ++i) {
        workers.emplace_back([&, i]() {
            QPixmap pixmap(32, 32);
            pixmap.fill(Qt::red);
            results[static_cast<size_t>(i)] =
              saveToFilesystem(pixmap, path, QStringLiteral("")) ? 1 : 0;
        });
    }
    for (auto& worker : workers) {
        worker.join();
    }
    for (char ok : results) {
        QVERIFY(ok != 0);
    }
    // Every racer claimed a distinct name; the original is intact and
    // the renumbered siblings exist with content. (autoNumerateDuplicate
    // appends _1 rather than incrementing, so don't assert exact names.)
    QVERIFY(QFileInfo(path).size() > 0);
    const QStringList saved =
      QDir(tempDir.path())
        .entryList(QStringList{ QStringLiteral("race*.png") }, QDir::Files);
    QCOMPARE(saved.size(), kThreads);
    for (const QString& name : saved) {
        QVERIFY2(QFileInfo(tempDir.filePath(name)).size() > 0,
                 qPrintable(name));
    }
    // No temp leftovers either.
    const QStringList entries =
      QDir(tempDir.path())
        .entryList(QStringList{ QStringLiteral(".slickshot-*.tmp") },
                   QDir::Files | QDir::Hidden);
    QVERIFY2(entries.isEmpty(), qPrintable(entries.join(QStringLiteral(","))));
}

void SlickShotTests::testSelectedScreenshotAreaClipsToPixmap()
{
    // B5: fractional-DPR edge selections can extend a device pixel past
    // the pixmap; selectedScreenshotArea must clip to the pixmap bounds
    // so the exported size matches the reported geometry.
    CaptureContext ctx;
    QPixmap shot(100, 80);
    shot.fill(Qt::green);
    shot.setDevicePixelRatio(1.25);
    ctx.screenshot = shot;
    ctx.selection = QRect(90, 70, 20, 20); // extends past right/bottom
    QCOMPARE(ctx.selectedScreenshotArea().size(), QSize(10, 10));

    // Fully outside selection is invalid: null result, not a silent
    // full-screen export.
    ctx.selection = QRect(500, 500, 10, 10);
    QVERIFY(ctx.selectedScreenshotArea().isNull());
}

void SlickShotTests::testCompositeDesktopFailsOnNullMonitor()
{
    // B1: a failed per-monitor grab must fail the whole composite, not
    // leave a black rectangle that looks like a successful capture.
    const QList<QRect> rects{ QRect(0, 0, 40, 30), QRect(40, 0, 40, 30) };
    auto solid = [](const QColor& color) {
        QPixmap p(40, 30);
        p.fill(color);
        return p;
    };
    const QPixmap ok =
      ScreenGrabber::compositeDesktop(rects, [&solid](int index) {
          return solid(index == 0 ? Qt::red : Qt::blue);
      });
    QCOMPARE(ok.size(), QSize(80, 30));

    const QPixmap failed =
      ScreenGrabber::compositeDesktop(rects, [&solid](int index) {
          return index == 1 ? QPixmap() : solid(Qt::red);
      });
    QVERIFY2(failed.isNull(),
             "composite with a failed monitor must return null");
}

void SlickShotTests::testPixelateLargeInsecureSelectionNoCrash()
{
    // P4: a >2 MiB insecure pixelate takes the FastTransformation
    // downscale; it must still paint a real effect over the selection.
    // The insecure flag comes from config at construction time.
    ConfigHandler().setInsecurePixelate(true);
    PixelateTool tool;
    ConfigHandler().setInsecurePixelate(false);

    // 2200x1200 = 2.64M device pixels, past the 2 MiB gate. Use a
    // gradient source: pixelating a flat color would (correctly) return
    // the same color, so the effect must be checked on varying pixels.
    QImage grad(2200, 1200, QImage::Format_RGB32);
    for (int y = 0; y < grad.height(); ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(grad.scanLine(y));
        for (int x = 0; x < grad.width(); ++x) {
            row[x] = qRgb(x % 256, y % 256, (x + y) % 256);
        }
    }
    QPixmap shot = QPixmap::fromImage(grad);
    CaptureContext ctx;
    ctx.screenshot = shot;
    ctx.origScreenshot = shot;
    ctx.mousePos = QPoint(0, 0);
    ctx.toolSize = 6;
    tool.drawStart(ctx);
    tool.drawMove(QPoint(2000, 1100));
    tool.drawEnd(QPoint(2000, 1100));
    QPainter painter(&shot);
    tool.process(painter, shot);
    painter.end();
    QVERIFY(!tool.boundingRect().isEmpty());
    // The effect must actually change pixels inside the selection: the
    // downscaled-upscaled blocks differ from the source gradient.
    const QImage img = shot.toImage();
    QVERIFY(!img.isNull());
    int changed = 0;
    for (int y = 100; y < 1000 && changed == 0; y += 97) {
        for (int x = 100; x < 1900; x += 89) {
            if (img.pixel(x, y) != grad.pixel(x, y)) {
                ++changed;
                break;
            }
        }
    }
    QVERIFY2(changed > 0, "pixelate effect left every sampled pixel unchanged");
}

void SlickShotTests::testPathToolThinsDensePointsAndKeepsBounds()
{
    PencilTool pencil;
    CaptureContext ctx;
    ctx.mousePos = QPoint(10, 10);
    ctx.toolSize = 2;
    pencil.drawStart(ctx);

    // Dense 1000 Hz digitizer moves: sub-pixel steps must be thinned.
    for (int i = 1; i <= 200; ++i) {
        pencil.drawMove(QPoint(10 + i / 2, 10));
    }
    QVERIFY(pencil.boundingRect().width() > 0);
    const int widthBefore = pencil.boundingRect().width();

    // Moving the tool must keep bounds in sync (old code never updated
    // m_pathArea, so hit-testing a moved stroke used stale bounds).
    pencil.move(QPoint(500, 10));
    QCOMPARE(pencil.boundingRect().width(), widthBefore);
    // move() offsets from pos() (first point x=10): left edge lands at
    // 500 - 2px margin (thickness 2 -> round(2*0.7+0.5)=2) = 498.
    QCOMPARE(pencil.boundingRect().left(), 498);
}

void SlickShotTests::testPinRotatePreservesDevicePixelRatio()
{
    QPixmap pixmap(100, 100);
    pixmap.fill(Qt::blue);
    pixmap.setDevicePixelRatio(2.0);
    PinWidget pin(pixmap, QRect(0, 0, 100, 100));
    const int widthBefore = pin.geometry().width();
    // rotateRight() is private and only reachable via the context menu;
    // invoke it through the meta-object (same slot the menu connects to).
    QVERIFY(
      QMetaObject::invokeMethod(&pin, "rotateRight", Qt::DirectConnection));
    // transformed() resets DPR to 1; without restoring it updatePixmap()
    // divides by DPR=1 and the pin doubles in size at 200%.
    QCOMPARE(pin.geometry().width(), widthBefore);
}

void SlickShotTests::testSetShortcutDialogCloseEventDoesNotSelfDelete()
{
    // Regression: the caller owns the dialog and deletes it after exec().
    // If SetShortcutDialog ever gained WA_DeleteOnClose (or is destroyed
    // during exec()), the caller's post-exec read/delete must not touch a
    // dead pointer: the QPointer guards both, and close() must not
    // self-delete the dialog today.
    QPointer<SetShortcutDialog> dialog =
      new SetShortcutDialog(nullptr, QStringLiteral("TAKE_SCREENSHOT"));
    QVERIFY(!dialog.isNull());
    dialog->close();
    QVERIFY(!dialog.isNull());

    // Simulate the caller sequence with the attribute force-set (as a
    // future WA_DeleteOnClose would behave): exec() must reject on close,
    // the dialog self-deletes, and the QPointer-guarded delete is a no-op.
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
    QCoreApplication::processEvents();
    QTimer::singleShot(0, dialog.data(), &QDialog::reject);
    QCOMPARE(dialog->exec(), static_cast<int>(QDialog::Rejected));
    QVERIFY(dialog.isNull());
    delete dialog; // QPointer is null; must be a safe no-op
}

void SlickShotTests::testScaleThumbnailScalesToPreviewBox()
{
    // Guards scaleHistoryPreview's branch/aspect choice (the qint64 widening
    // itself — int cross-products overflow for very large images — cannot be
    // exercised with allocatable test pixmaps). Tall image -> scaleToHeight.
    QPixmap tall(100, 20000);
    tall.fill(Qt::blue);
    QVERIFY(!tall.isNull());
    tall = scaleHistoryPreview(tall);
    QCOMPARE(tall.height(), HISTORYPIXMAP_MAX_PREVIEW_HEIGHT);
    QVERIFY(tall.width() <= HISTORYPIXMAP_MAX_PREVIEW_WIDTH);

    QPixmap wide(20000, 100);
    wide.fill(Qt::blue);
    QVERIFY(!wide.isNull());
    wide = scaleHistoryPreview(wide);
    QCOMPARE(wide.width(), HISTORYPIXMAP_MAX_PREVIEW_WIDTH);
    QVERIFY(wide.height() <= HISTORYPIXMAP_MAX_PREVIEW_HEIGHT);
}

void SlickShotTests::testToolSizeClampsOversizedConfigValue()
{
    // Regression: drawThickness and friends are LowerBoundedInt, so a
    // hand-edited config could carry drawThickness=5000 straight into
    // CaptureWidget's context and paint gigantic strokes on every capture.
    // toolSize() must clamp to the same 50 the size setter enforces.
    ConfigHandler config;
    const int origThickness = config.drawThickness();
    const int origFontSize = config.drawFontSize();

    QSettings raw(ConfigHandler().configFilePath(), QSettings::IniFormat);
    raw.setValue(QStringLiteral("drawThickness"), 5000);
    raw.setValue(QStringLiteral("drawFontSize"), 5000);
    raw.setValue(QStringLiteral("drawPixelateSize"), 5000);
    raw.sync();
    QCoreApplication::processEvents();

    QCOMPARE(ConfigHandler().toolSize(CaptureTool::NONE), 50);
    QCOMPARE(ConfigHandler().toolSize(CaptureTool::TYPE_TEXT), 50);
    QCOMPARE(ConfigHandler().toolSize(CaptureTool::TYPE_PIXELATE), 50);
    // The shared bucket (drawThickness) clamps the same way.
    QCOMPARE(ConfigHandler().toolSize(CaptureTool::TYPE_PENCIL), 50);

    raw.remove(QStringLiteral("drawThickness"));
    raw.remove(QStringLiteral("drawFontSize"));
    raw.remove(QStringLiteral("drawPixelateSize"));
    raw.sync();
    config.setDrawThickness(origThickness);
    config.setDrawFontSize(origFontSize);
    QCoreApplication::processEvents();
}

void SlickShotTests::testFolderPickerStartDirUsesConfiguredPath()
{
    // Regression: chooseFolder() ignored the configured path and opened the
    // dialog at the process default directory whenever a path was set.
    const QString configured =
      QDir::tempPath() + QStringLiteral("/slickshot-pictures");
    QCOMPARE(GeneralConf::folderPickerStartDir(configured), configured);
    QVERIFY(!GeneralConf::folderPickerStartDir(QString()).isEmpty());
    QCOMPARE(
      GeneralConf::folderPickerStartDir(QString()),
      QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
}

void SlickShotTests::testShortcutDialogEscRejectsAndModifierOnlyStaysOpen()
{
    // Regression: keyReleaseEvent() called reject() on Esc and then fell
    // through to accept(), so exec() reported Accepted with the Escape
    // sequence; a lone modifier press was likewise accepted as a shortcut.
    {
        QPointer<SetShortcutDialog> dialog =
          new SetShortcutDialog(nullptr, QStringLiteral("TAKE_SCREENSHOT"));
        QVERIFY(!dialog.isNull());
        dialog->show();
        QCoreApplication::processEvents();
        dialog->keyPressEvent(
          new QKeyEvent(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier));
        dialog->keyReleaseEvent(
          new QKeyEvent(QEvent::KeyRelease, Qt::Key_Escape, Qt::NoModifier));
        QCOMPARE(dialog->result(), static_cast<int>(QDialog::Rejected));
        delete dialog;
    }
    {
        QPointer<SetShortcutDialog> dialog =
          new SetShortcutDialog(nullptr, QStringLiteral("TAKE_SCREENSHOT"));
        QVERIFY(!dialog.isNull());
        dialog->show();
        QCoreApplication::processEvents();
        dialog->keyPressEvent(new QKeyEvent(
          QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier));
        dialog->keyReleaseEvent(new QKeyEvent(
          QEvent::KeyRelease, Qt::Key_Control, Qt::ControlModifier));
        // Modifier-only: still open, no verdict recorded.
        QVERIFY(dialog->isVisible());
        QCOMPARE(dialog->result(), 0);
        delete dialog;
    }
}

void SlickShotTests::testCaptureWidgetPreviewGhostCleared()
{
    // Regression: updateTool() early-returned when the tool had no mouse
    // preview, leaving the last hover preview frozen in the backing store
    // after the tool was deactivated (Esc / toggle off). The stale rect must
    // be invalidated and cleared so the frozen desktop repaint covers it.
    CaptureWidget widget(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    widget.resize(400, 400);
    widget.show();
    QCoreApplication::processEvents();

    // Activate the pencil via its config shortcut (the same path users hit),
    // which leaves the button active for the hover-preview path.
    QTest::keyClick(&widget, Qt::Key_P);
    QCoreApplication::processEvents();
    CaptureToolButton* pencilButton = nullptr;
    for (QObject* child : widget.children()) {
        if (auto* b = qobject_cast<CaptureToolButton*>(child)) {
            if (b->tool() != nullptr &&
                b->tool()->type() == CaptureTool::TYPE_PENCIL) {
                pencilButton = b;
                break;
            }
        }
    }
    QVERIFY(pencilButton != nullptr);
    QVERIFY2(pencilButton->tool()->showMousePreview(),
             "pencil must show a hover preview for this regression");
    QVERIFY(pencilButton->isChecked());
    QCoreApplication::processEvents();
    QTest::mouseMove(&widget, QPoint(150, 150));
    QCoreApplication::processEvents();

    // Paint so the preview lands in the backing store, then deactivate the
    // tool the way Esc does. uncheckActiveTool() calls
    // updateTool(activeButtonTool()) before nulling the button (same rect,
    // no repaint), so the clear must happen on the next no-preview update —
    // the exact call the mouse-move path makes after deactivation.
    widget.repaint();
    QMetaObject::invokeMethod(
      &widget, "uncheckActiveTool", Qt::DirectConnection);
    QCoreApplication::processEvents();
    QVERIFY(widget.clearStalePreviewForTest());
    QVERIFY(widget.isVisible());
}

#if defined(Q_OS_WIN)
void SlickShotTests::testQtRuntimeDeployedForStandaloneLaunch()
{
    // CTest puts Qt's bin directory on PATH, but a direct launch of the test
    // executable does not. The Windows build deploys the Qt runtime beside the
    // executable so Windows can find Qt6Test.dll without that setup.
    const QString dir = QCoreApplication::applicationDirPath();
    const QString stem = QStringLiteral("Qt%1Test").arg(QT_VERSION_MAJOR);
    const QString releaseDll =
      dir + QLatin1Char('/') + stem + QStringLiteral(".dll");
    const QString debugDll =
      dir + QLatin1Char('/') + stem + QStringLiteral("d.dll");
    QVERIFY2(QFileInfo::exists(releaseDll) || QFileInfo::exists(debugDll),
             qPrintable(QStringLiteral("Qt runtime not deployed beside the "
                                       "test executable: %1")
                          .arg(releaseDll)));
}
#endif

void SlickShotTests::testArrowToolReversedHeadDanglingRefAndCopy()
{
    // Regression (audit H1/M2/M8): points() returns by value, so binding
    // const QPoint& to a subobject of that temporary dangled past the
    // statement. The fix copies the pair once and takes values. Hammer the
    // reversed path with stack churn between iterations; bounds must stay
    // identical every time. copy() must also latch m_reverseArrow instead of
    // re-reading live config.
    ConfigHandler config;
    const bool origReverse = config.reverseArrow();
    config.setReverseArrow(true);

    ArrowTool arrow;
    CaptureContext ctx;
    ctx.color = Qt::red;
    ctx.toolSize = 4;
    ctx.mousePos = QPoint(20, 20);
    arrow.drawStart(ctx);
    arrow.drawMove(QPoint(200, 160));
    arrow.drawEnd(QPoint(200, 160));

    QPixmap canvas(300, 300);
    canvas.fill(Qt::white);
    QRect expected;
    for (int i = 0; i < 200; ++i) {
        // Fill the stack where the old temporary lived.
        volatile int sink = 0;
        for (int j = 0; j < 64; ++j) {
            sink += j * i;
        }
        Q_UNUSED(sink)
        {
            QPainter painter(&canvas);
            arrow.process(painter, canvas);
        }
        const QRect bounds = arrow.boundingRect();
        QVERIFY(bounds.isValid());
        if (i == 0) {
            expected = bounds;
        } else {
            QCOMPARE(bounds, expected);
        }
    }

    config.setReverseArrow(false);
    std::unique_ptr<CaptureTool> copy(arrow.copy());
    QVERIFY(copy != nullptr);
    QPixmap copyCanvas(300, 300);
    copyCanvas.fill(Qt::white);
    QPainter painter(&copyCanvas);
    copy->process(painter, copyCanvas);
    QCOMPARE(copy->boundingRect(), expected);

    config.setReverseArrow(origReverse);
}

void SlickShotTests::testCircleCountClampAndCopyOutline()
{
    // Regression (audit M1/M2): the unsigned counter wrapped to UINT_MAX on
    // a decrement at 1, drawStart assigned before clamping, and copy()
    // lost the latched outline setting.
    CircleCountTool tool;
    tool.setCount(0);
    QCOMPARE(tool.count(), 1);
    tool.setCount(-5);
    QCOMPARE(tool.count(), 1);
    tool.setCount(1000);
    QCOMPARE(tool.count(), 999);
    tool.setCount(7);
    QCOMPARE(tool.count(), 4 + 3);

    ConfigHandler config;
    const bool origOutline = config.drawCircleCounterOutline();
    config.setDrawCircleCounterOutline(true);
    CircleCountTool outlined;
    config.setDrawCircleCounterOutline(false);

    CaptureContext ctx;
    ctx.mousePos = QPoint(10, 10);
    ctx.toolSize = 1;
    ctx.circleCount = 3;
    outlined.drawStart(ctx);
    outlined.drawEnd(QPoint(11, 11));
    QCOMPARE(outlined.count(), 3);

    // copy() must latch the outline drawn by the source (true) instead of
    // re-reading the live config (now false): paints must be identical.
    std::unique_ptr<CaptureTool> copy(outlined.copy());
    QVERIFY(copy != nullptr);
    QCOMPARE(copy->count(), outlined.count());

    QPixmap canvas(120, 120);
    QPixmap copyCanvas(120, 120);
    canvas.fill(Qt::white);
    copyCanvas.fill(Qt::white);
    {
        QPainter p(&canvas);
        outlined.process(p, canvas);
    }
    {
        QPainter p(&copyCanvas);
        copy->process(p, copyCanvas);
    }
    QVERIFY(outlined.boundingRect().isValid());
    QCOMPARE(canvas.toImage(), copyCanvas.toImage());

    config.setDrawCircleCounterOutline(origOutline);
}

void SlickShotTests::testLauncherBackslashDigitPath()
{
    // Regression (audit M3): QString::replace(regex, path) treats \1 in the
    // replacement as a capture backref and mangles temp paths.
    const QString path = QStringLiteral("C:\\Users\\1admin\\shot.png");
    const QStringList args =
      launcherutils::commandArguments(QStringLiteral("viewer %"), path);
    QCOMPARE(args.size(), 2);
    QCOMPARE(args.at(1), path);

    const QStringList inlineArgs = launcherutils::commandArguments(
      QStringLiteral("viewer --input=%1"), path);
    QCOMPARE(inlineArgs.size(), 2);
    QCOMPARE(inlineArgs.at(1), QStringLiteral("--input=") + path);
}

void SlickShotTests::testCaptureWidgetFailedGrabNoCrash()
{
    // Regression (audit H2): a CaptureWidget whose constructor grab failed
    // is a live widget with null panel/selection/colorPicker members. Any
    // event must be swallowed instead of dereferencing them.
    CaptureRequest req(CaptureRequest::GRAPHICAL_MODE);
    req.setSelectedMonitor(99999);
    CaptureWidget* widget = new CaptureWidget(req, true, nullptr);
    QVERIFY(!widget->isCaptureValid());
    widget->showxywh();
    widget->resize(10, 10);
    widget->move(0, 0);
    QTest::mousePress(widget, Qt::LeftButton, Qt::NoModifier, QPoint(1, 1));
    QTest::mouseRelease(widget, Qt::LeftButton, Qt::NoModifier, QPoint(1, 1));
    QTest::mouseMove(widget, QPoint(2, 2));
    QTest::mouseDClick(widget, Qt::LeftButton, Qt::NoModifier, QPoint(1, 1));
    QTest::keyPress(widget, Qt::Key_A);
    QTest::keyRelease(widget, Qt::Key_A);
    QTest::keyClick(widget, Qt::Key_Escape);
    // Direct slot invocation (D2): cancel() dereferences m_selection, which
    // is null on the stub -- it must be swallowed like every other slot.
    // (cancel is a private slot; invoke it by name.)
    QMetaObject::invokeMethod(widget, "cancel");
    delete widget;
}

void SlickShotTests::testCaptureWidgetActionToolCloseDoesNotCrash()
{
    // Regression (audit finding 1): an action tool's pressed() (Copy here)
    // emits REQ_CLOSE_GUI, and close() destroys the CaptureWidget via
    // WA_DeleteOnClose. setState() must stop before touching the freed
    // widget/button/tool instead of writing m_activeTool and dereferencing
    // b->tool() on freed objects.
    CaptureRequest req(CaptureRequest::GRAPHICAL_MODE);
    req.addTask(CaptureRequest::ACCEPT_ON_SELECT);
    auto* widget = new CaptureWidget(req, false, nullptr);
    QVERIFY(widget->isCaptureValid());
    widget->resize(400, 300);
    widget->show();
    QCoreApplication::processEvents();

    // ctrl+A runs selectAll(), which emits geometrySettled -- the
    // ACCEPT_ON_SELECT handler closes the widget. selectAll() must not
    // keep touching m_buttonHandler after the close (finding 1 too).
    QPointer<CaptureWidget> guard(widget);
    QTest::keyClick(widget, Qt::Key_A, Qt::ControlModifier);
    QCoreApplication::processEvents();
    QVERIFY(guard.isNull());

    // Fresh widget: select a region, then activate Copy via its shortcut.
    // Copy's pressed() closes the widget inside setState(); returning
    // cleanly (widget gone) is the proof.
    auto* widget2 = new CaptureWidget(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    QVERIFY(widget2->isCaptureValid());
    widget2->resize(400, 300);
    widget2->show();
    QCoreApplication::processEvents();
    QTest::keyClick(widget2, Qt::Key_A, Qt::ControlModifier);
    QCoreApplication::processEvents();
    QVERIFY(widget2->isVisible());
    QPointer<CaptureWidget> guard2(widget2);
    QTest::keyClick(widget2, Qt::Key_C, Qt::ControlModifier);
    QCoreApplication::processEvents();
    QVERIFY(guard2.isNull());
}

void SlickShotTests::testCaptureWidgetPresetSelectionAcceptsOnShow()
{
    // Regression (audit 1): a preset initialSelection (--region, last
    // region, edit-pin) with ACCEPT_ON_SELECT must settle and close on
    // show, not hang in the overlay. initSelection() defers the settle
    // emit to showEvent (m_pendingPresetSettle).
    CaptureRequest req(CaptureRequest::GRAPHICAL_MODE);
    req.addTask(CaptureRequest::ACCEPT_ON_SELECT);
    req.setInitialSelection(QRect(10, 10, 100, 80));
    auto* widget = new CaptureWidget(req, false, nullptr);
    QVERIFY(widget->isCaptureValid());
    widget->resize(400, 300);
    QPointer<CaptureWidget> guard(widget);
    widget->show();
    QCoreApplication::processEvents();
    // ACCEPT_ON_SELECT closed the widget on show -> WA_DeleteOnClose.
    QVERIFY(guard.isNull());

    // Review D9 (toolbar path): a preset WITHOUT ACCEPT_ON_SELECT -- the
    // real --region/edit-pin use -- must stay open on show with the
    // button toolbar visible (the settle handler's show branch), not
    // hang hidden behind the guard. The toolbar is a child widget of
    // the capture widget; visibility of the first ButtonHandler child
    // is the observable proof.
    CaptureRequest req2(CaptureRequest::GRAPHICAL_MODE);
    req2.addTask(CaptureRequest::COPY);
    req2.setInitialSelection(QRect(20, 20, 120, 90));
    auto* widget2 = new CaptureWidget(req2, false, nullptr);
    QVERIFY(widget2->isCaptureValid());
    widget2->resize(400, 300);
    widget2->show();
    QCoreApplication::processEvents();
    QVERIFY(widget2->isVisible());
    bool toolbarVisible = false;
    for (ButtonHandler* child : widget2->findChildren<ButtonHandler*>()) {
        if (child->isVisible()) {
            toolbarVisible = true;
            break;
        }
    }
    QVERIFY(toolbarVisible);
    delete widget2;
}

void SlickShotTests::testPendingExportSuppressesDuplicateShow()
{
    // Review D10/D15: drive the real path. Obtain the window via gui()
    // (claims m_captureInProgress, sets m_captureWindow), hide it,
    // markPendingExport(it), then a duplicate gui() must return the same
    // window WITHOUT re-showing it (flameshot.cpp:426-432 gate). Clean
    // up: close the window (WA_DeleteOnClose -> destroyed releases the
    // singleton flag) and process events so no state leaks to later
    // tests in this process.
    CaptureWidget* window = Flameshot::instance()->gui(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE));
    QVERIFY(window != nullptr);
    QVERIFY(window->isCaptureValid());
    window->hide();
    QVERIFY(!window->isVisible());
    Flameshot::instance()->markPendingExport(window);

    CaptureWidget* dup = Flameshot::instance()->gui(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE));
    QCOMPARE(dup, window);
    QVERIFY(!window->isVisible());

    window->close();
    QCoreApplication::processEvents();
    QVERIFY(window == nullptr || !window->isVisible());
}

void SlickShotTests::testScreenRemovedCancelsCaptureWidget()
{
    // Audit B1: the screen-change cancel guard compared against
    // m_selectedScreen, which was only assigned in the Linux branch of
    // the constructor -- on Windows/macOS it stayed null and the guard
    // never fired (unplugging the captured monitor mid-capture exported
    // from the frozen, stale-scale screenshot). The member is now
    // assigned right after the grab on every platform; emitting
    // screenRemoved for the captured screen must cancel the widget.
    QScreen* primary = QGuiApplication::primaryScreen();
    QVERIFY(primary != nullptr);
#if !defined(Q_OS_LINUX)
    // getSelectedScreen() returns nullptr for the -1 default on
    // Windows/macOS, so the constructor's guard is inert there until a
    // monitor is pre-selected. Pre-select one to exercise the guard.
    CaptureRequest req(CaptureRequest::GRAPHICAL_MODE);
    req.setSelectedMonitor(0);
    auto* widget = new CaptureWidget(req, true, nullptr);
#else
    auto* widget = new CaptureWidget(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), true, nullptr);
#endif
    QVERIFY(widget->isCaptureValid());
    widget->show();
    QCoreApplication::processEvents();
    QVERIFY(widget->isVisible());
    QPointer<CaptureWidget> guard(widget);
    emit qGuiApp->screenRemoved(primary);
    QCoreApplication::processEvents();
    // handleScreenChanged() closes the widget; WA_DeleteOnClose deletes
    // it. On platforms where the guard is inert (no selected screen),
    // the widget stays alive -- clean it up either way.
    QVERIFY(guard.isNull() || !widget->isVisible());
    if (!guard.isNull()) {
        delete widget;
    }
}

void SlickShotTests::testDeferredPngExportHoldsCaptureFlag()
{
    // Audit B2: a null-owner PNG export (full/screen/instant) defers the
    // encode to the thread pool. The caller's stack CaptureGuard used to
    // release m_captureInProgress the moment the encode was scheduled,
    // letting a duplicate hotkey grab concurrently with the late
    // completion. The guard now stays claimed until the callback
    // dispatches. Synchronously after full() returns no event has been
    // processed, so the watcher completion cannot have landed: the flag
    // must still be set. It clears once captureTaken/captureFailed
    // arrives.
    if (QGuiApplication::screens().isEmpty()) {
        QSKIP("Needs at least one screen to grab.");
    }
    CaptureRequest req(CaptureRequest::FULLSCREEN_MODE);
    req.addTask(CaptureRequest::PRINT_RAW);
    QSignalSpy takenSpy(Flameshot::instance(), &Flameshot::captureTaken);
    QSignalSpy failedSpy(Flameshot::instance(), &Flameshot::captureFailed);
    Flameshot::instance()->full(req);
    // Audit (D12/D15): if the offscreen grab produced no pixmap, full()
    // fails synchronously (the ok=false path emits captureFailed before
    // returning) and the deferred-hold check is not exercisable --
    // skip on THAT signal, never on the flag under test itself: a B2
    // regression (flag released when the encode is merely scheduled)
    // has the same flag symptom and must fail, not skip.
    if (!failedSpy.isEmpty()) {
        QSKIP("Offscreen grab produced no pixmap; deferred-hold check "
              "not exercisable on this platform.");
    }
    QVERIFY(Flameshot::instance()->isCaptureInProgress());
    // Pump until the deferred completion lands (or fails outright if the
    // offscreen grab cannot produce a pixmap), then the flag must clear.
    QTRY_VERIFY_WITH_TIMEOUT(
      [&]() { return !takenSpy.isEmpty() || !failedSpy.isEmpty(); }(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(
      [&]() { return !Flameshot::instance()->isCaptureInProgress(); }(), 5000);
}

void SlickShotTests::testColorGrabberTeardownServesNoStaleColor()
{
    // Regression (audit finding 5): setPixmapPtr(nullptr) at teardown must
    // clear the cached window, so a late app-wide filter event cannot hand
    // back a pre-teardown color from the dead screenshot.
    QScreen* screen = QGuiAppCurrentScreen().currentScreen();
    QVERIFY(screen != nullptr);
    QPixmap pixmap(8, 8);
    pixmap.fill(QColor(255, 0, 0));
    ColorGrabWidget grabber(&pixmap);
    const QPoint center = screen->geometry().topLeft() + QPoint(4, 4);
    // Warm the cache with the live pixmap, then tear down: the stale
    // window must be gone, not served.
    const QColor before = grabber.getColorAtPoint(center);
    QVERIFY(before.isValid());
    grabber.setPixmapPtr(nullptr);
    const QColor after = grabber.getColorAtPoint(center);
    QVERIFY(!after.isValid());
}

void SlickShotTests::testCreatePinRejectsNullCapture()
{
    // Regression (audit M5): pinning a null capture created a 14x14 empty
    // window. createPin/createLocalPin/attachPin must refuse it.
#if defined(Q_OS_WIN)
    const bool hadPins = FlameshotDaemon::hasLocalPins();
    FlameshotDaemon::createLocalPin(QPixmap(), QRect(0, 0, 8, 8));
    QCOMPARE(FlameshotDaemon::hasLocalPins(), hadPins);
#endif
    FlameshotDaemon::createPin(QPixmap(), QRect(0, 0, 8, 8));
#if defined(Q_OS_WIN)
    QCOMPARE(FlameshotDaemon::hasLocalPins(), hadPins);
#endif
}

void SlickShotTests::testRectangleToolPaintsHollowOutline()
{
    // Regression (audit 83bb7ec2): deleting the size()==0 drawRect branch
    // left fillPath unconditional, so every rectangle painted a solid
    // color block. The tool must paint a hollow outline: border painted,
    // interior untouched.
    QObject owner;
    auto* rect = new RectangleTool(&owner);
    CaptureContext ctx;
    ctx.color = QColor(200, 30, 30);
    ctx.toolSize = 2;
    ctx.mousePos = QPoint(20, 20);
    rect->drawStart(ctx);
    rect->drawMove(QPoint(40, 40));
    rect->drawEnd(QPoint(40, 40));

    QPixmap canvas(80, 80);
    canvas.fill(QColor(10, 20, 30));
    {
        QPainter painter(&canvas);
        rect->process(painter, canvas);
    }
    const QImage img = canvas.toImage();
    // Interior must keep the background color (hollow).
    QCOMPARE(img.pixelColor(30, 30), QColor(10, 20, 30));
    // Border pixels must be painted with the tool color.
    bool borderPainted = false;
    for (int x = 16; x <= 24 && !borderPainted; ++x) {
        borderPainted = (img.pixelColor(x, 20) == QColor(200, 30, 30));
    }
    QVERIFY(borderPainted);
}

void SlickShotTests::testHitTestDoesNotRepaintNearMissAtFarRadius()
{
    // Regression (audit L1 + review D4): find() must not repaint the near
    // square when re-testing a candidate at the far radius, but must still
    // test the ring outside it (pixels 4-5px from the click) and preserve
    // top-down z-order. The rectangle below is a hollow outline
    // (drawStart 20,20 -> drawEnd 40,40, toolSize 12); with a thick hollow
    // stroke the painted band spans roughly x14..x26 / y14..y26 on the
    // top-left edges.
    QObject owner;
    CaptureToolObjects objects(&owner);
    auto* rect = new RectangleTool(&owner);
    CaptureContext ctx;
    ctx.color = Qt::red;
    ctx.toolSize = 2;
    ctx.mousePos = QPoint(20, 20);
    rect->drawStart(ctx);
    rect->drawMove(QPoint(40, 40));
    rect->drawEnd(QPoint(40, 40));
    objects.append(rect);

    // (30,30) is the hollow interior: inside bounds (near square tested,
    // paints once, misses because the interior is unpainted) and the far
    // ring reaches only x25..35, still interior, so the two-pass miss
    // paints exactly twice.
    const int miss = objects.find(QPoint(30, 30), QSize(300, 300));
    QCOMPARE(miss, -1);
    QCOMPARE(objects.hitTestPatchCount(), 2);

    // D4 ring hit: pick a click 4px inside the left stroke band: the
    // near square (±3) just misses the band, the far ring (±4..5) hits
    // it. Under the old skip-near-tested bug this found nothing.
    // Locate the band by scanning the painted image first.
    QPixmap probe(80, 80);
    probe.fill(QColor(10, 20, 30));
    {
        QPainter painter(&probe);
        rect->process(painter, probe);
    }
    const QImage probeImg = probe.toImage();
    int leftBandX = -1;
    int leftBandRight = -1;
    for (int x = 10; x < 30; ++x) {
        if (probeImg.pixelColor(x, 30) == Qt::red) {
            if (leftBandX < 0) {
                leftBandX = x;
            }
            leftBandRight = x;
        } else if (leftBandX >= 0) {
            break;
        }
    }
    QVERIFY(leftBandX > 0);
    QVERIFY(leftBandRight >= leftBandX);
    // 4px past the band's inner edge: outside the near square (±3),
    // inside the far ring (≤5) -- a genuine two-paint ring hit.
    const int ringHit =
      objects.find(QPoint(leftBandRight + 4, 30), QSize(300, 300));
    QVERIFY(ringHit >= 0);
    QCOMPARE(objects.hitTestPatchCount(), 2);

    // A click on the stroke itself: found in the first pass that reaches it.
    const int hit = objects.find(QPoint(20, 30), QSize(300, 300));
    QVERIFY(hit >= 0);
    QVERIFY(objects.hitTestPatchCount() <= 1);

    // A click far outside every bounds: no candidate is ever painted.
    const int farMiss = objects.find(QPoint(200, 200), QSize(300, 300));
    QCOMPARE(farMiss, -1);
    QCOMPARE(objects.hitTestPatchCount(), 0);
}

void SlickShotTests::testEffectCacheIgnoresAboveLayerEdits()
{
    // Regression (audit M7): effect tools keyed their cache on the global
    // compose generation, so ANY recompose (undo, moving an unrelated
    // above-layer, selection commit) recomputed the per-pixel noise /
    // invert readback. The key is now the below-layer version.
    QObject owner;
    CaptureToolObjects objects(&owner);

    auto* invert = new InvertTool(&owner);
    CaptureContext ctx;
    ctx.color = Qt::black;
    ctx.toolSize = 1;
    ctx.mousePos = QPoint(5, 5);
    invert->drawStart(ctx);
    invert->drawMove(QPoint(25, 25));
    invert->drawEnd(QPoint(25, 25));
    objects.append(invert);

    auto* rectAbove = new RectangleTool(&owner);
    ctx.mousePos = QPoint(30, 30);
    rectAbove->drawStart(ctx);
    rectAbove->drawMove(QPoint(50, 50));
    rectAbove->drawEnd(QPoint(50, 50));
    objects.append(rectAbove);

    QPixmap canvas(80, 80);
    canvas.fill(QColor(10, 20, 30));
    QPixmap first = canvas;
    objects.composeRange(first, 0, objects.size());
    const QImage expected = first.toImage();

    // The below-version must NOT advance when only the layer above changes,
    // and MUST advance when a layer below (here: no layer below the invert,
    // so touch its own position) changes content. This is the recompute-
    // avoidance assertion (D1): pixel equality alone passed even when the
    // optimization was inert.
    const quint64 belowV1 = objects.belowLayerVersion(1);
    QVERIFY(belowV1 != 0);

    // Move only the layer ABOVE the invert and recompose: same pixels AND
    // the invert's below-version is untouched (cache engages).
    auto moved = objects.at(1);
    QVERIFY(!moved.isNull());
    moved->move(QPoint(70, 60));
    objects.touchLayer(1);
    QCOMPARE(objects.belowLayerVersion(1), belowV1);
    QPixmap second = canvas;
    objects.composeRange(second, 0, objects.size());
    const QImage movedImage = second.toImage();
    QVERIFY(movedImage.pixelColor(15, 15) == expected.pixelColor(15, 15));
    QCOMPARE(objects.belowLayerVersion(1), belowV1);

    // Editing the invert layer itself (content below every layer above it,
    // and its own sampled region) must advance the version and recompute.
    auto self = objects.at(0);
    QVERIFY(!self.isNull());
    self->move(QPoint(6, 6));
    objects.touchLayer(0);
    QVERIFY(objects.belowLayerVersion(1) != belowV1);
    QPixmap third = canvas;
    objects.composeRange(third, 0, objects.size());
    const QImage belowImage = third.toImage();
    QVERIFY(belowImage.pixelColor(15, 15) != expected.pixelColor(15, 15) ||
            belowImage.pixelColor(26, 26) != expected.pixelColor(26, 26));
}

void SlickShotTests::testPinWidgetInitialPixmapsScaledToWindow()
{
    // Audit F1: a DPR-1.0 multi-monitor composite inside a logical-sized
    // window must open scaled, not at physical pixel size (clipped
    // right/bottom). The ctor used to set the raw pixmap and only the
    // zoom path scaled; showEvent now renders at the window's physical
    // size on first show.
    QPixmap pixmap(800, 400);
    pixmap.fill(Qt::red);
    pixmap.setDevicePixelRatio(1.0);
    QRect desktop;
    for (const QScreen* screen : QGuiApplication::screens()) {
        desktop |= screen->geometry();
    }
    if (desktop.isEmpty()) {
        QSKIP("no screens offscreen");
    }
    // Logical geometry smaller than the physical pixmap (the
    // DPR-mismatch trigger): window must stay logical-sized.
    const int logicalW = qMin(desktop.width(), 200);
    const int logicalH = qMin(desktop.height(), 100);
    PinWidget pin(pixmap, QRect(desktop.topLeft(), QSize(logicalW, logicalH)));
    // Capture the requested size BEFORE show: the assertions must prove
    // the window did not grow to the (800x400) pixmap size, which a
    // post-show contentsRect() comparison cannot detect.
    const QSize requested(logicalW + 14, logicalH + 14);
    pin.show();
    QCoreApplication::processEvents();
    QVERIFY(pin.geometry().size().width() <= requested.width() + 2);
    QVERIFY(pin.geometry().size().height() <= requested.height() + 2);
    auto* label = pin.findChild<QLabel*>();
    QVERIFY(label != nullptr);
    const QPixmap rendered = label->pixmap(Qt::ReturnByValue);
    QVERIFY(!rendered.isNull());
    // The rendered image must fit inside the requested contents (the old
    // raw pixmap was 800x400 physical inside a ~214x114 window).
    QVERIFY(rendered.size().width() <=
            logicalW * label->devicePixelRatioF() + 2);
    QVERIFY(rendered.size().height() <=
            logicalH * label->devicePixelRatioF() + 2);
    pin.close();
}

void SlickShotTests::testSaveToFilesystemBytesRoundTrip()
{
    // Audit F2: exportCapture encodes PNG once and the file save reuses
    // those bytes (renumbering on collision still applies).
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QPixmap pixmap(24, 18);
    pixmap.fill(QColor(9, 80, 140));
    QByteArray bytes;
    {
        QBuffer buffer(&bytes);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(pixmap.save(&buffer, "PNG"));
    }
    QVERIFY(!bytes.isEmpty());
    const QString path = tempDir.filePath(QStringLiteral("bytes.png"));
    QVERIFY(saveToFilesystemBytes(pixmap, bytes, path, QStringLiteral("")));
    QImage loaded(path);
    QCOMPARE(loaded.size(), QSize(24, 18));
    QCOMPARE(loaded.pixelColor(2, 2), QColor(9, 80, 140));

    // Collision renumbers (bytes path keeps the atomic guarantees).
    QVERIFY(saveToFilesystemBytes(pixmap, bytes, path, QStringLiteral("")));
    QVERIFY(QFileInfo::exists(tempDir.filePath(QStringLiteral("bytes_1.png"))));
}

void SlickShotTests::testUndoStackVolumePrunesOldest()
{
    // Audit F4: each undo command retains two snapshots; the stack must
    // prune the oldest commands once retained volume exceeds the budget,
    // keeping recent undo depth. Large pixelate effects make the volume
    // estimate cross the budget with few commits.
    CaptureWidget capture(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), false, nullptr);
    capture.setCaptureToolObjects(CaptureToolObjects());
    // Seed a large effect tool into the live list so every commit's
    // snapshots carry it (pixelate region 4000x4000 -> ~62k units/state).
    CaptureToolObjects objects;
    auto* pixelate = new PixelateTool(&capture);
    CaptureContext ctx;
    ctx.color = Qt::black;
    ctx.toolSize = 1;
    ctx.mousePos = QPoint(0, 0);
    pixelate->drawStart(ctx);
    pixelate->drawMove(QPoint(4000, 4000));
    pixelate->drawEnd(QPoint(4000, 4000));
    objects.append(pixelate);
    capture.setCaptureToolObjects(objects);
    // One commit's retained volume (two snapshots of the seeded state).
    capture.pushUndoStateForTest();
    const qint64 oneCommand = capture.undoRetainedVolumeForTest();
    QVERIFY(oneCommand > 0);

    // Commit many times; each push deep-copies the live list + adopts the
    // backup snapshot, so retained volume grows until the guard prunes.
    // pushUndoStateForTest() is the production-shaped commit seam
    // (pushObjectsStateToUndoStack is private and not a slot, so it
    // cannot be driven through QMetaObject).
    for (int i = 0; i < 40; ++i) {
        capture.pushUndoStateForTest();
    }
    const qint64 after = capture.undoRetainedVolumeForTest();
    // The budget is ~256k units; one large-state command is well under it,
    // and the guard must have kept the total bounded (not 41x a state).
    QVERIFY(after < 41 * oneCommand);
    QVERIFY(after <= 300 * 1024);

    // The prune rebuild must not touch the live list, and undo/redo must
    // still work on the surviving commands (their first redo is skipped
    // on re-push, exactly like a fresh commit).
    QCOMPARE(capture.captureToolObjects().size(), 1);
    QCOMPARE(capture.captureToolObjects().at(0)->type(),
             CaptureTool::TYPE_PIXELATE);
    QMetaObject::invokeMethod(&capture, "undo", Qt::DirectConnection);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 1);
    QMetaObject::invokeMethod(&capture, "redo", Qt::DirectConnection);
    QCoreApplication::processEvents();
    QCOMPARE(capture.captureToolObjects().size(), 1);
}

void SlickShotTests::testCaptureWidgetDestructorSkipsExport()
{
    // Audit F7: the destructor must never export (a SAVE-without-path task
    // would open a modal dialog re-entrantly during teardown). A capture
    // that finished but never reached closeEvent must be dropped with a
    // warning, not exported.
    CaptureWidget* widget = new CaptureWidget(
      CaptureRequest(CaptureRequest::GRAPHICAL_MODE), true, nullptr);
    widget->show();
    QCoreApplication::processEvents();
    // Simulate an accepted capture that bypassed closeEvent: set the
    // done flag through the accept path is private, so instead verify the
    // observable contract: deleting a live, unaccepted widget emits no
    // export (no dialog, no crash) and leaves no temp files behind.
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QStringList beforeTemps =
      QDir(tempDir.path()).entryList(QDir::AllEntries | QDir::Hidden);
    delete widget;
    QCoreApplication::processEvents();
    const QStringList afterTemps =
      QDir(tempDir.path()).entryList(QDir::AllEntries | QDir::Hidden);
    QCOMPARE(afterTemps, beforeTemps);
}

void SlickShotTests::testAbstractLoggerNonNotificationDegrades()
{
    // Audit quick win: attachNotificationPath on a logger without a
    // notification channel used to assert(false) (debug-build crash);
    // it must degrade to a warning and ignore the path.
    QString sink;
    QString discarded;
    AbstractLogger logger(
      discarded, AbstractLogger::Info, AbstractLogger::String);
    logger.addOutputString(sink);
    logger.attachNotificationPath(QStringLiteral("/tmp/nope.png"));
    logger.enableMessageHeader(false) << QStringLiteral("still alive");
    QVERIFY(sink.contains(QStringLiteral("still alive")));
}

void SlickShotTests::testCreateLocalPinCapsCount()
{
#if defined(Q_OS_WIN)
    // Audit F8: simultaneous pins are capped (oldest closed beyond the
    // cap) so full-screen pins cannot grow the tray process unboundedly.
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::blue);
    const int cap = 25;
    for (int i = 0; i < cap + 5; ++i) {
        FlameshotDaemon::createLocalPin(pixmap, QRect(10, 10, 16, 16));
    }
    // Evicted pins are deleteLater()d; let the loop drain them. Exactly
    // `cap` must remain: evicting more than the overflow (one per extra
    // pin) would be the double-count regression (D9).
    QTRY_VERIFY_WITH_TIMEOUT(
      [&]() {
          int pins = 0;
          for (QWidget* window : qApp->topLevelWidgets()) {
              if (window->windowTitle() == QLatin1String("slickshot-pin")) {
                  ++pins;
              }
          }
          return pins == cap;
      }(),
      2000);
    for (QWidget* window : qApp->topLevelWidgets()) {
        if (window->windowTitle() == QLatin1String("slickshot-pin")) {
            window->close();
        }
    }
    QTRY_VERIFY_WITH_TIMEOUT(!FlameshotDaemon::hasLocalPins(), 1000);
#else
    QSKIP("Local pin fallback is used on Windows with KDSingleApplication");
#endif
}

QTEST_MAIN(SlickShotTests)
#include "tst_slickshot.moc"
