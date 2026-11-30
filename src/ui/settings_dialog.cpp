#include "settings_dialog.h"

#include "../core/i18n.h"
#include "../core/pilltext.h"
#include "../core/sessions.h"
#include "../core/timeutil.h"
#include "../core/weather.h"
#include "../paths.h"
#include "../services/archive.h"
#include "../services/poller.h"
#include "../services/wintrust.h"
#include "version.h"
#include "tabs/common.h"
#include "widgets.h"

#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QColorDialog>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QLocale>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMouseEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTimeZone>
#include <QUrl>
#include <QVBoxLayout>
#include <QPointer>
#include <QWheelEvent>

namespace f1::ui {

namespace {
constexpr int BUTTON_GAP = 8;   // between buttons side by side
}  // namespace

namespace {

QString tr(const char* s) { return T(QString::fromUtf8(s)); }

// A small chevron for combo and spin boxes, written once to the cache folder.
QString arrowFile(const QString& color, bool up) {
    const QString path = QDir(paths::cacheDir())
                             .filePath(QStringLiteral("chevron_%1%2.svg").arg(up ? QStringLiteral("up_") : QStringLiteral("down_"),
                                                                            QString(color).remove(u'#')));
    if (!QFile::exists(path)) {
        QFile f(path);
        if (f.open(QIODevice::WriteOnly))
            f.write(QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"%1\" "
                                   "stroke-width=\"3\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"%2\"/></svg>")
                        .arg(color, up ? QStringLiteral("M6 15l6 -6l6 6") : QStringLiteral("M6 9l6 6l6 -6"))
                        .toUtf8());
    }
    return QDir::fromNativeSeparators(path);
}

// A wheel over a drop-down or number box that isn't focused scrolls the page instead of changing
// the value under the mouse.
class WheelScrollsPage : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* obj, QEvent* ev) override {
        if (ev->type() == QEvent::Wheel && obj->isWidgetType() && !static_cast<QWidget*>(obj)->hasFocus()) {
            for (QWidget* w = static_cast<QWidget*>(obj)->parentWidget(); w; w = w->parentWidget())
                if (auto* sa = qobject_cast<QAbstractScrollArea*>(w)) {
                    QApplication::sendEvent(sa->verticalScrollBar(), ev);
                    break;
                }
            return true;
        }
        return false;
    }
};

// The tick inside a checked toggle box (same glyph as BatteryHub's settings).
QString checkFile(const QString& color) {
    const QString path = QDir(paths::cacheDir()).filePath(QStringLiteral("check_%1.svg").arg(QString(color).remove(u'#')));
    if (!QFile::exists(path)) {
        QFile f(path);
        if (f.open(QIODevice::WriteOnly))
            f.write(QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"%1\" "
                                   "stroke-width=\"3\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M5 12l5 5l10 -10\"/></svg>")
                        .arg(color)
                        .toUtf8());
    }
    return QDir::fromNativeSeparators(path);
}

// While a colour / file / message box is open, the tray popup must not hide itself (it checks
// the "f1_hold" property of its window).
struct Hold {
    QPointer<QWidget> win;
    explicit Hold(QWidget* w) : win(w->window()) { win->setProperty("f1_hold", win->property("f1_hold").toInt() + 1); }
    ~Hold() {
        if (win) win->setProperty("f1_hold", std::max(0, win->property("f1_hold").toInt() - 1));
    }
};

}  // namespace

QString dialogStylesheet(const Theme& t, bool embedded) {
    const QString arrow = arrowFile(t.muted, false), up = arrowFile(t.muted, true), tick = checkFile(t.onSurface);
    QString css = QStringLiteral(R"(
    QDialog { background:%SURFACE%; color:%ON%; }
    QWidget#page, QWidget#settingsForm { background:%PAGEBG%; color:%ON%; }
    QLabel { color:%ON%; background:transparent; }
    QLabel[hint="true"] { color:%MUTED%; font-size:%HINTPX%px; }
    QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox { background:#24243A; color:%ON%;
        border:1px solid %OUTLINE%; border-radius:%6%px; padding:%4%px %6%px; min-height:%18%px;
        selection-background-color:%ACCENT%; selection-color:%ONACCENT%; }
    QComboBox { combobox-popup: 0; padding-right:%24%px; }
    QComboBox:hover, QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover { border-color:%MUTED%; }
    QComboBox:focus, QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus { border-color:%ACCENT%; }
    QComboBox:disabled, QLineEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled, QPushButton:disabled
        { color:%OUTLINE%; }
    QComboBox::drop-down { subcontrol-origin:padding; subcontrol-position:center right; width:%22%px; border:none; }
    QComboBox::down-arrow { image:url(%ARROW%); width:%10%px; height:%10%px; }
    QComboBox QAbstractItemView { border:1px solid %OUTLINE%; outline:0; padding:%2%px; }
    QComboBox QAbstractItemView::item { min-height:%24%px; padding:%2%px %8%px; }
    QComboBox QAbstractItemView { background:#24243A; color:%ON%; selection-background-color:%ACCENT%;
        selection-color:%ONACCENT%; }
    QSpinBox, QDoubleSpinBox { padding-right:%22%px; }
    QSpinBox::up-button, QDoubleSpinBox::up-button { subcontrol-origin:border; subcontrol-position:top right;
        width:%20%px; border:none; border-left:1px solid %OUTLINE%; border-top-right-radius:%6%px; background:#2A2A40; }
    QSpinBox::down-button, QDoubleSpinBox::down-button { subcontrol-origin:border; subcontrol-position:bottom right;
        width:%20%px; border:none; border-left:1px solid %OUTLINE%; border-bottom-right-radius:%6%px; background:#2A2A40; }
    QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover,
    QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover { background:#383852; }
    QSpinBox::up-arrow, QDoubleSpinBox::up-arrow { image:url(%UP%); width:%9%px; height:%9%px; }
    QSpinBox::down-arrow, QDoubleSpinBox::down-arrow { image:url(%ARROW%); width:%9%px; height:%9%px; }
    QToolTip { background:#24243A; color:%ON%; border:1px solid %OUTLINE%; padding:4px 6px; }
    QCheckBox { color:%ON%; spacing:%8%px; background:transparent; }
    QCheckBox::indicator { width:%16%px; height:%16%px; border:1px solid %OUTLINE%; border-radius:%3%px; background:#24243A; }
    QCheckBox::indicator:hover { border-color:%MUTED%; }
    QCheckBox::indicator:checked { image:url(%TICK%); }
    QCheckBox::indicator:disabled { background:transparent; }
    QPushButton { background:#2A2A40; color:%ON%; border:1px solid %OUTLINE%; border-radius:%6%px;
        padding:%5%px %12%px; }
    QPushButton:hover { background:#33334C; }
    QPushButton:default { background:%ACCENT%; color:%ONACCENT%; border:none; }
    QScrollArea { background:transparent; border:none; }
    )");
    css.replace(QStringLiteral("%SURFACE%"), t.surface).replace(QStringLiteral("%ON%"), t.onSurface);
    css.replace(QStringLiteral("%PAGEBG%"), embedded ? QStringLiteral("transparent") : t.surface);
    css.replace(QStringLiteral("%MUTED%"), t.muted).replace(QStringLiteral("%OUTLINE%"), t.outline);
    css.replace(QStringLiteral("%ACCENT%"), t.accent).replace(QStringLiteral("%ONACCENT%"), t.onAccent());
    css.replace(QStringLiteral("%ARROW%"), arrow).replace(QStringLiteral("%UP%"), up).replace(QStringLiteral("%TICK%"), tick);
    css.replace(QStringLiteral("%HINTPX%"), QString::number(std::max(6, qRound(12 * t.scale * t.fontScale))));
    for (int v : {24, 22, 20, 18, 16, 12, 10, 9, 8, 6, 5, 4, 3, 2})   // sizes follow the interface scale
        css.replace(QStringLiteral("%%1%").arg(v), QString::number(t.px(v)));
    return css;
}

QList<SettingsPage> settingsPages() {
    return {{QStringLiteral("general"), T(QStringLiteral("General"))},     {QStringLiteral("appearance"), T(QStringLiteral("Appearance"))},
            {QStringLiteral("taskbar"), T(QStringLiteral("Taskbar"))},     {QStringLiteral("formula1"), T(QStringLiteral("Formula 1"))},
            {QStringLiteral("live"), T(QStringLiteral("Live data"))},      {QStringLiteral("about"), T(QStringLiteral("About"))}};
}

int settingsPageIndex(const QString& key) {
    const QList<SettingsPage> pages = settingsPages();
    for (int i = 0; i < pages.size(); ++i)
        if (pages[i].key == key) return i;
    return 0;
}

// ── toggle ───────────────────────────────────────────────────────────────────

Toggle::Toggle(const QString& text, bool checked, QWidget* parent) : QWidget(parent) {
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    box = new QCheckBox();
    box->setChecked(checked);
    box->setAccessibleName(text);
    label = new QLabel(text);
    label->setWordWrap(true);
    label->setAttribute(Qt::WA_TransparentForMouseEvents);
    lay->addWidget(box, 0, Qt::AlignTop);
    lay->addWidget(label, 1);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
}

void Toggle::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && isEnabled() && rect().contains(e->position().toPoint())) box->toggle();
}

void Toggle::changeEvent(QEvent* e) {
    if (e->type() == QEvent::EnabledChange) {   // greyed text while disabled
        label->setProperty("hint", !isEnabled());
        label->style()->unpolish(label);
        label->style()->polish(label);
    }
    QWidget::changeEvent(e);
}

QStringList zoneNames() {
    QStringList out;
    for (const QByteArray& id : QTimeZone::availableTimeZoneIds()) {
        const QString z = QString::fromUtf8(id);
        if (z.contains(u'/') && !z.startsWith(QStringLiteral("Etc/")) && !z.startsWith(QStringLiteral("SystemV/"))) out << z;
    }
    out.sort();
    out.removeDuplicates();
    return out.isEmpty() ? QStringList{QStringLiteral("Europe/Copenhagen"), QStringLiteral("Europe/London")} : out;
}

const QMap<QString, QString>& settingsTips() {
    static const QMap<QString, QString> tips = {
        // General
        {QStringLiteral("start_win"), tr("Launch F1DockTimers automatically when you sign in to Windows.")},
        {QStringLiteral("auto_update"), tr("Ask GitHub once a day whether a newer F1DockTimers exists. Sends no personal data.")},
        {QStringLiteral("start_min"), tr("On: start quietly in the tray. Off: open the panel at launch.")},
        {QStringLiteral("widget_on"), tr("A movable F1 panel that stays on your desktop.")},
        {QStringLiteral("default_tab"), tr("Tab the panel opens on. Live and Grid take over automatically during a session / after qualifying.")},
        {QStringLiteral("time_fmt"), tr("How session times are written: 14:00 or 02:00 PM.")},
        {QStringLiteral("tz"), tr("Zone for all session times. Automatic follows Windows. Click, then type to jump (e.g. \"Europe/Co\").")},
        {QStringLiteral("sched_h"), tr("How often the race calendar is checked for changes.")},
        {QStringLiteral("stand_h"), tr("How often driver/team standings and the last result are refreshed.")},
        // Appearance
        {QStringLiteral("accent_btn"), tr("Highlight colour: selected tab, countdown, favourites.")},
        {QStringLiteral("font_fam"), tr("Noto Sans is the original look; Monospace uses Cascadia Mono / Consolas.")},
        {QStringLiteral("font_scale"), tr("Text size in the panel and widget.")},
        {QStringLiteral("ui_scale"), tr("Size of the whole panel and widget, on top of Windows display scaling.")},
        {QStringLiteral("pop_op"), tr("How see-through the tray panel background is.")},
        {QStringLiteral("wid_op"), tr("How see-through the desktop widget background is (text stays solid).")},
        {QStringLiteral("anim"), tr("Circuit fade-in, start lights sequence and popup slide.")},
        {QStringLiteral("on_top"), tr("Keep the desktop widget above other windows.")},
        {QStringLiteral("click_through"), tr("Mouse clicks go through the widget. Turn this off again from the tray icon menu.")},
        {QStringLiteral("locked"), tr("Stop the widget from being moved or resized by accident.")},
        {QStringLiteral("remember"), tr("Restore the widget where you left it after a restart.")},
        {QStringLiteral("dbl"), tr("What a double-click on the desktop widget does.")},
        // Taskbar
        {QStringLiteral("pill_on"), tr("Small countdown next to the tray icons. Hides itself over fullscreen games.")},
        {QStringLiteral("p_style"), tr("Noctalia: dark box with accent text. Match taskbar: transparent with Windows colours. Custom: your colours.")},
        {QStringLiteral("p_bg"), tr("Background colour (Custom style).")},
        {QStringLiteral("p_bg_op"), tr("Background see-through amount (Custom style). 0 % = only text.")},
        {QStringLiteral("p_text"), tr("Colour of the first line (Custom style).")},
        {QStringLiteral("p_text2"), tr("Colour of the second line (Custom style).")},
        {QStringLiteral("p_live"), tr("Colour used while a session is live (Custom style).")},
        {QStringLiteral("p_border"), tr("Thin outline around the countdown box.")},
        {QStringLiteral("p_border_c"), tr("Outline colour (Custom style).")},
        {QStringLiteral("p_radius"), tr("Rounded corners. 0 = square box.")},
        {QStringLiteral("p_width"), tr("Fixed width, or Automatic to fit the text. You can also drag the box's left edge on the taskbar.")},
        {QStringLiteral("p_hmode"), tr("Automatic leaves a small gap, Full fills the taskbar height, Custom uses the pixel value.")},
        {QStringLiteral("p_height"), tr("Box height in pixels (Custom height).")},
        {QStringLiteral("p_offset"), tr("Distance from the tray icons. You can also drag the box along the taskbar.")},
        {QStringLiteral("p_font"), tr("Largest text size. With auto-fit the text shrinks when it would not fit.")},
        {QStringLiteral("p_autofit"), tr("Shrink the text so it always fits inside the box.")},
        {QStringLiteral("p_bold"), tr("Write the first line in bold.")},
        {QStringLiteral("p_align"), tr("Text alignment inside the box.")},
        {QStringLiteral("p_lines"), tr("One compact line or two lines.")},
        {QStringLiteral("p_preset"), tr("Ready-made layouts. Fills the four line fields below.")},
        {QStringLiteral("p_top"), tr("What the first line shows. Use the {tokens} listed below.")},
        {QStringLiteral("p_bottom"), tr("What the second line shows.")},
        {QStringLiteral("p_ltop"), tr("First line while a session is live.")},
        {QStringLiteral("p_lbottom"), tr("Second line while a session is live.")},
        // Formula 1
        {QStringLiteral("cd_target"),
         tr("Next race: big countdown always to the Grand Prix (LIGHTS OUT in 4d 9h).\nNext session: counts to whatever is next "
            "(NEXT · PRACTICE 1 in 2d 6h), LIGHTS OUT for the race.\nAlso used by the tray tooltip. The taskbar countdown always "
            "shows the next session.")},
        {QStringLiteral("fav_driver"), tr("Shown in the accent colour in every table.")},
        {QStringLiteral("fav_team"), tr("Team shown in the accent colour in every table.")},
        {QStringLiteral("team_colors"), tr("Coloured bar beside each driver and team.")},
        {QStringLiteral("n_race"), tr("Windows notification before the race starts.")},
        {QStringLiteral("n_quali"), tr("Windows notification before qualifying starts.")},
        {QStringLiteral("n_sprint"), tr("Windows notification before the sprint starts.")},
        {QStringLiteral("lead"), tr("How many minutes before the session the notification appears.")},
        {QStringLiteral("n_results"), tr("After qualifying, the sprint and the race: a notification with the top 3.\nNot shown while "
                                         "spoiler-free mode hides the results.")},
        {QStringLiteral("spoiler"), tr("Hides results, grid, live timing and standings once a qualifying, sprint or race has started, "
                                       "until you press Show results. For when you watch later.")},
        // Live data
        {QStringLiteral("live_mode"),
         tr("OpenF1 Free: no account; full results ~20–30 min after each session.\nFree + F1 live stream: live order and gaps "
            "during sessions from F1's own (unofficial) stream, full results from OpenF1 afterwards. May stop working at any time.\n"
            "OpenF1 Sponsor: official live data during sessions; needs a paid OpenF1 account.")},
        {QStringLiteral("user"), tr("Your OpenF1 account e-mail (Sponsor plan only).")},
        {QStringLiteral("pw"), tr("Stored in Windows Credential Manager, never in files or logs.")},
        {QStringLiteral("live_delay"),
         tr("Holds live timing back by this many seconds so it matches the broadcast you are watching (TV and streams "
            "usually run 10–60 s behind). Covers the order, gaps, flags, race control and the session clock.\nTip: note "
            "when a car crosses the line on screen and in the Live tab, and enter the difference. 0 = no delay.")},
        {QStringLiteral("older_rounds"),
         tr("Shows the round picker in Drivers, Constructors and Last and downloads the rounds you pick (Jolpica and "
            "OpenF1). Off: only the latest round, and no requests for older ones.")},
        {QStringLiteral("debug"), tr("Show Grid and Live outside race weekends using the last session's data. For testing.")},
    };
    return tips;
}

SettingsForm::SettingsForm(Settings* settings, DataStore* store, const Theme& theme, std::function<void()> save,
                           CredentialStore creds, int page, bool embedded, QWidget* parent)
    : QWidget(parent), m_s(settings), m_store(store), m_t(theme), m_save(std::move(save)), m_creds(std::move(creds)) {
    setObjectName(QStringLiteral("settingsForm"));
    setAttribute(Qt::WA_StyledBackground, true);
    setFont(theme.font(13));
    setStyleSheet(dialogStylesheet(theme, embedded));
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, theme.px(8), theme.px(4), 0);
    for (QWidget* w : {general(), appearance(), taskbar(), formula1(), live(), about()}) {
        w->setObjectName(QStringLiteral("page"));
        w->layout()->setContentsMargins(0, 0, 0, 0);
        if (auto* f = qobject_cast<QFormLayout*>(w->layout())) {
            f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
            // a row too wide for the panel puts its field under the label instead of clipping it
            f->setRowWrapPolicy(QFormLayout::WrapLongRows);
            f->setVerticalSpacing(theme.px(8));
            f->setHorizontalSpacing(theme.px(12));
        }
        w->hide();
        root->addWidget(w);
        m_pages << w;
    }
    root->addStretch(1);
    m_built = true;
    updatePreview();
    applyTips();
    tidyInputs();
    m_page = -1;
    setPage(page);
    watchChanges();
}

void SettingsForm::setPage(int page) {
    page = std::clamp(page, 0, static_cast<int>(m_pages.size()) - 1);
    for (int i = 0; i < m_pages.size(); ++i) m_pages[i]->setVisible(i == page);
    const bool changedPage = page != m_page;
    m_page = page;
    if (changedPage) Q_EMIT pageChanged(page);
}

void SettingsForm::markDirty() {
    if (m_dirty) return;
    m_dirty = true;
    Q_EMIT changed();
}

void SettingsForm::watchChanges() {
    for (auto* w : findChildren<QCheckBox*>()) connect(w, &QCheckBox::toggled, this, &SettingsForm::markDirty);
    for (auto* w : findChildren<QComboBox*>()) connect(w, &QComboBox::currentIndexChanged, this, &SettingsForm::markDirty);
    for (auto* w : findChildren<QSpinBox*>()) connect(w, &QSpinBox::valueChanged, this, &SettingsForm::markDirty);
    for (auto* w : findChildren<QDoubleSpinBox*>()) connect(w, &QDoubleSpinBox::valueChanged, this, &SettingsForm::markDirty);
    for (auto* w : findChildren<QLineEdit*>())
        if (!qobject_cast<QAbstractSpinBox*>(w->parentWidget())) connect(w, &QLineEdit::textChanged, this, &SettingsForm::markDirty);
}

void SettingsForm::tidyInputs() {
    // Drop-downs show their choice in full (the open list too); the row wraps when there's no room.
    // The wheel scrolls the page unless the field has focus.
    auto* wheel = new WheelScrollsPage(this);
    for (QComboBox* c : findChildren<QComboBox*>()) {
        c->view()->setMinimumWidth(c->view()->sizeHintForColumn(0) + m_t.px(28));
        c->setMinimumWidth(c->sizeHint().width());
    }
    for (QWidget* w : findChildren<QWidget*>())
        if (qobject_cast<QComboBox*>(w) || qobject_cast<QAbstractSpinBox*>(w)) {
            w->setFocusPolicy(Qt::StrongFocus);
            w->installEventFilter(wheel);
        }
}

void SettingsForm::section(QFormLayout* f, const QString& text) {
    // A heading inside a page ("NOTIFICATIONS"), like the other tabs' headings.
    auto* w = new Text(text.toUpper(), m_t, 11, true, m_t.muted, Qt::AlignLeft, 0.3);
    w->setMinimumHeight(w->sizeHint().height() + m_t.px(10));
    f->addRow(w);
}

void SettingsForm::applyTips() {
    // Hover help on the field and on its label.
    const QList<QFormLayout*> forms = findChildren<QFormLayout*>();
    for (auto it = settingsTips().begin(); it != settingsTips().end(); ++it) {
        QWidget* w = m_controls.value(it.key());
        if (!w) continue;
        w->setToolTip(it.value());
        if (auto* tg = qobject_cast<Toggle*>(w->parentWidget())) tg->setToolTip(it.value());
        for (QFormLayout* f : forms)
            if (QWidget* lab = f->labelForField(w)) lab->setToolTip(it.value());
    }
}

QLabel* SettingsForm::hintLabel(const QString& text) {
    auto* lab = new QLabel(text);
    lab->setWordWrap(true);
    lab->setProperty("hint", true);
    return lab;
}

Toggle* SettingsForm::check(const QString& name, const QString& label, bool value) {
    auto* c = new Toggle(label, value);
    reg(name, c->box);
    return c;
}

QComboBox* SettingsForm::combo(const QString& name, const QList<std::pair<QString, QString>>& options, const QString& value) {
    auto* c = new QComboBox();
    for (const auto& [val, label] : options) c->addItem(label, val);
    c->setCurrentIndex(std::max(0, c->findData(value)));
    reg(name, c);
    return c;
}

QPushButton* SettingsForm::colorButton(const QString& name, const QString& value) {
    auto* b = new QPushButton();
    auto show = [this, b](const QString& c) {
        const QString hex = QColor::fromString(c).name().toUpper();
        b->setProperty("color", hex);
        const QString fg = QColor::fromString(c).lightnessF() > 0.55 ? QStringLiteral("#000000") : QStringLiteral("#FFFFFF");
        b->setText(hex);
        b->setStyleSheet(QStringLiteral("background:%1; color:%2; border:1px solid %3;").arg(hex, fg, m_t.outline));
    };
    show(value);
    connect(b, &QPushButton::clicked, this, [this, b, show] {
        QColor c;
        {
            Hold hold(this);
            c = QColorDialog::getColor(QColor::fromString(b->property("color").toString()), this, T(QStringLiteral("Colour")));
        }
        if (c.isValid()) {
            show(c.name());
            updatePreview();
            markDirty();
        }
    });
    reg(name, b);
    return b;
}

QString SettingsForm::colorOf(const QString& name) const { return m_controls.value(name)->property("color").toString(); }

// â”€â”€ pages â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€

QWidget* SettingsForm::general() {
    const Settings& s = *m_s;
    auto* w = new QWidget();
    auto* f = new QFormLayout(w);
    section(f, T(QStringLiteral("Start-up")));
    auto* startWin = check(QStringLiteral("start_win"), T(QStringLiteral("Start with Windows")), s.start_with_windows);
    f->addRow(startWin);
    f->addRow(check(QStringLiteral("start_min"), T(QStringLiteral("Start minimized to the tray (no popup at launch)")), s.start_minimized));
    f->addRow(check(QStringLiteral("widget_on"), T(QStringLiteral("Show the desktop widget")), s.widget_enabled));
    section(f, T(QStringLiteral("Display")));
    f->addRow(T(QStringLiteral("Default tab")),
              combo(QStringLiteral("default_tab"),
                    {{QStringLiteral("schedule"), T(QStringLiteral("Schedule"))}, {QStringLiteral("drivers"), T(QStringLiteral("Drivers"))},
                     {QStringLiteral("constructors"), T(QStringLiteral("Teams"))}},
                    s.default_tab));
    f->addRow(T(QStringLiteral("Time format")),
              combo(QStringLiteral("time_fmt"),
                    {{QStringLiteral("24h"), T(QStringLiteral("24-hour"))}, {QStringLiteral("12h"), T(QStringLiteral("12-hour"))}},
                    s.time_format));
    auto* units = combo(QStringLiteral("units"),
                        {{QStringLiteral("metric"), T(QStringLiteral("Metric (°C, km/h)"))},
                         {QStringLiteral("imperial"), T(QStringLiteral("Imperial (°F, mph)"))}},
                        s.units);
    units->setToolTip(T(QStringLiteral("Units for the weather forecast and track conditions.")));
    f->addRow(T(QStringLiteral("Units")), units);
    auto* tz = new QComboBox();
    tz->setMaxVisibleItems(16);
    tz->setToolTip(T(QStringLiteral("Click, then type to jump, e.g. \"Europe/Co\"")));
    tz->addItem(T(QStringLiteral("Automatic (Windows: {system_zone_name})"), {{"system_zone_name", systemZoneName()}}),
                QStringLiteral("auto"));
    for (const QString& z : zoneNames()) tz->addItem(z, z);
    tz->setCurrentIndex(std::max(0, tz->findData(s.timezone)));
    reg(QStringLiteral("tz"), tz);
    f->addRow(T(QStringLiteral("Time zone")), tz);
    auto* lang = new QComboBox();
    lang->addItem(T(QStringLiteral("Automatic (Windows language)")), QStringLiteral("auto"));
    for (const auto& l : i18n::available({paths::builtinLangDir(), paths::userLangDir()})) lang->addItem(l.name, l.code);
    lang->setCurrentIndex(std::max(0, lang->findData(s.language)));
    reg(QStringLiteral("lang"), lang);
    auto* langFolder = new QPushButton(T(QStringLiteral("Open language folder")));
    langFolder->setToolTip(T(QStringLiteral("Add your own translation here: copy _template.txt, translate it and restart.")));
    connect(langFolder, &QPushButton::clicked, this, [] {
        // Create the user language folder with a fresh copy of the template, then open it.
        const QString folder = paths::userLangDir();
        QDir().mkpath(folder);
        const QString tpl = QDir(paths::builtinLangDir()).filePath(QStringLiteral("_template.txt"));
        const QString dst = QDir(folder).filePath(QStringLiteral("_template.txt"));
        if (QFile::exists(tpl)) {
            QFile::remove(dst);
            QFile::copy(tpl, dst);
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    });
    auto* row = new QHBoxLayout();
    row->setSpacing(BUTTON_GAP);
    row->addWidget(lang, 1);
    row->addWidget(langFolder);
    f->addRow(T(QStringLiteral("Language")), row);
    f->addRow(hintLabel(T(QStringLiteral("A new language takes effect after restarting F1DockTimers."))));
    section(f, T(QStringLiteral("Data")));
    for (const auto& [name, value] : {std::pair{QStringLiteral("sched_h"), s.schedule_refresh_h},
                                      std::pair{QStringLiteral("stand_h"), s.standings_refresh_h}}) {
        auto* sp = new QDoubleSpinBox();
        sp->setRange(0.5, 48);
        sp->setSuffix(QStringLiteral(" h"));
        sp->setValue(value);
        reg(name, sp);
        f->addRow(name == u"sched_h" ? T(QStringLiteral("Schedule refresh")) : T(QStringLiteral("Standings refresh")), sp);
    }
    f->addRow(check(QStringLiteral("older_rounds"), T(QStringLiteral("Load older rounds (round picker)")), s.load_older_rounds));
    row = new QHBoxLayout();
    row->setSpacing(BUTTON_GAP);
    auto* b1 = new QPushButton(T(QStringLiteral("Refresh data now")));
    connect(b1, &QPushButton::clicked, this, &SettingsForm::refreshRequested);
    auto* b2 = new QPushButton(T(QStringLiteral("Clear cache")));
    connect(b2, &QPushButton::clicked, this, [this] {
        Q_EMIT clearCacheRequested();
        Hold hold(this);
        QMessageBox::information(this, T(QStringLiteral("Cache")), T(QStringLiteral("Cache cleared. Data will be fetched again.")));
    });
    row->addWidget(b1);
    row->addWidget(b2);
    row->addStretch(1);
    f->addRow(row);
    section(f, T(QStringLiteral("Updates")));
    Toggle* autoUpdate = check(QStringLiteral("auto_update"), T(QStringLiteral("Check for updates automatically (once a day)")), s.check_updates);
    if (wintrust::isPackaged()) {
        // Microsoft Store copy: the Store installs updates; the GitHub check is switched off.
        autoUpdate->hide();
        f->addRow(hintLabel(T(QStringLiteral("Version {version}. Updates come automatically from the Microsoft Store."),
                              {{"version", QStringLiteral(F1_VERSION)}})));
    } else {
        f->addRow(autoUpdate);
        row = new QHBoxLayout();
        row->setSpacing(BUTTON_GAP);
        auto* b5 = new QPushButton(T(QStringLiteral("Check for updates (you have {version})"), {{"version", QStringLiteral(F1_VERSION)}}));
        connect(b5, &QPushButton::clicked, this, &SettingsForm::checkUpdatesRequested);
        row->addWidget(b5);
        row->addStretch(1);
        f->addRow(row);
    }
    row = new QHBoxLayout();
    row->setSpacing(BUTTON_GAP);
    section(f, T(QStringLiteral("Backup")));
    auto* b3 = new QPushButton(T(QStringLiteral("Export settings…")));
    b3->setToolTip(T(QStringLiteral("Save all settings to a .json file (no passwords)")));
    connect(b3, &QPushButton::clicked, this, &SettingsForm::exportSettings);
    auto* b4 = new QPushButton(T(QStringLiteral("Import settings…")));
    b4->setToolTip(T(QStringLiteral("Load settings from an exported .json file")));
    connect(b4, &QPushButton::clicked, this, &SettingsForm::importSettings);
    row->addWidget(b3);
    row->addWidget(b4);
    row->addStretch(1);
    f->addRow(row);
    return w;
}

QWidget* SettingsForm::appearance() {
    const Settings& s = *m_s;
    auto* w = new QWidget();
    auto* f = new QFormLayout(w);
    section(f, T(QStringLiteral("Colours and text")));
    auto* accentBtn = new QPushButton(s.accent);
    reg(QStringLiteral("accent_btn"), accentBtn);
    connect(accentBtn, &QPushButton::clicked, this, [this] {
        QColor c;
        {
            Hold hold(this);
            c = QColorDialog::getColor(QColor::fromString(m_accent), this, T(QStringLiteral("Accent colour")));
        }
        if (c.isValid()) {
            setAccent(c.name());
            markDirty();
        }
    });
    auto* reset = new QPushButton(T(QStringLiteral("Original")));
    connect(reset, &QPushButton::clicked, this, [this] {
        setAccent(QStringLiteral("#BCC2FF"));
        markDirty();
    });
    auto* row = new QHBoxLayout();
    row->setSpacing(BUTTON_GAP);
    row->addWidget(accentBtn);
    row->addWidget(reset);
    row->addStretch(1);
    f->addRow(T(QStringLiteral("Accent colour")), row);
    setAccent(s.accent);
    f->addRow(T(QStringLiteral("Typeface")),
              combo(QStringLiteral("font_fam"),
                    {{QStringLiteral("Noto Sans"), T(QStringLiteral("Noto Sans (original)"))}, {QStringLiteral("monospace"), T(QStringLiteral("Monospace"))}},
                    s.font_family));
    const std::tuple<const char*, const char*, int, int, int> spins[] = {
        {"font_scale", F1_TR_NOOP("Font size"), 70, 160, s.font_scale},
        {"ui_scale", F1_TR_NOOP("Interface scale"), 70, 200, s.ui_scale},
        {"pop_op", F1_TR_NOOP("Popup opacity"), 40, 100, s.popup_opacity},
        {"wid_op", F1_TR_NOOP("Widget background opacity"), 0, 100, s.widget_opacity}};
    for (const auto& [name, label, lo, hi, value] : spins) {
        auto* sp = new QSpinBox();
        sp->setRange(lo, hi);
        sp->setSuffix(QStringLiteral(" %"));
        sp->setValue(value);
        reg(QString::fromLatin1(name), sp);
        f->addRow(T(QString::fromLatin1(label)), sp);
    }
    f->addRow(check(QStringLiteral("anim"), T(QStringLiteral("Animations (circuit fade-in, start lights, popup slide)")), s.animations));
    section(f, T(QStringLiteral("Desktop widget")));
    f->addRow(check(QStringLiteral("on_top"), T(QStringLiteral("Always on top")), s.widget_always_on_top));
    f->addRow(check(QStringLiteral("click_through"), T(QStringLiteral("Click-through (mouse passes through; turn off from the tray menu)")),
                    s.widget_click_through));
    f->addRow(check(QStringLiteral("locked"), T(QStringLiteral("Lock position and size (pin)")), s.widget_locked));
    f->addRow(check(QStringLiteral("remember"), T(QStringLiteral("Remember position and size")), s.widget_remember_position));
    f->addRow(T(QStringLiteral("Double-click on widget")),
              combo(QStringLiteral("dbl"),
                    {{QStringLiteral("refresh"), T(QStringLiteral("Refresh data"))}, {QStringLiteral("panel"), T(QStringLiteral("Open the tray panel"))},
                     {QStringLiteral("settings"), T(QStringLiteral("Open settings"))}, {QStringLiteral("none"), T(QStringLiteral("Nothing"))}},
                    s.widget_double_click));
    return w;
}

QWidget* SettingsForm::taskbar() {
    const Settings& s = *m_s;
    auto* w = new QWidget();
    auto* f = new QFormLayout(w);
    f->addRow(check(QStringLiteral("pill_on"), T(QStringLiteral("Show the taskbar countdown beside the tray icons")), s.taskbar_pill));
    auto* embed = check(QStringLiteral("pill_embed"), T(QStringLiteral("Embed in the taskbar (experimental)")), s.pill_embed);
    embed->setToolTip(T(QStringLiteral("Puts the countdown inside the Windows taskbar instead of floating over it. It then hides with the "
                                       "taskbar (fullscreen games, auto-hide) and never covers menus. If it causes trouble, turn it off.")));
    f->addRow(embed);
    auto* dock = check(QStringLiteral("pill_dock"), T(QStringLiteral("Place next to other taskbar widgets")), s.pill_auto_dock);
    dock->setToolTip(T(QStringLiteral("Sits beside other apps' widgets in the taskbar (e.g. a battery monitor) instead of on top of "
                                      "them. Position then adds extra space from there.")));
    f->addRow(dock);
    m_preview = new PillPreview();
    f->addRow(m_preview);
    f->addRow(hintLabel(T(QStringLiteral("On the taskbar: drag to move · drag the left edge to resize · double-click it to reset."))));

    section(f, T(QStringLiteral("Look")));
    f->addRow(T(QStringLiteral("Style")),
              combo(QStringLiteral("p_style"),
                    {{QStringLiteral("noctalia"), T(QStringLiteral("Noctalia (dark panel, accent text)"))},
                     {QStringLiteral("taskbar"), T(QStringLiteral("Match my Windows taskbar (transparent, system colours)"))},
                     {QStringLiteral("custom"), T(QStringLiteral("Custom colours"))}},
                    s.pill_style));
    auto* bgOp = new QSpinBox();
    bgOp->setRange(0, 100);
    bgOp->setSuffix(QStringLiteral(" %"));
    bgOp->setValue(s.pill_bg_opacity);
    reg(QStringLiteral("p_bg_op"), bgOp);
    const std::pair<QString, QWidget*> customRows[] = {
        {T(QStringLiteral("Background")), colorButton(QStringLiteral("p_bg"), s.pill_bg)},
        {T(QStringLiteral("Background opacity")), bgOp},
        {T(QStringLiteral("First line colour")), colorButton(QStringLiteral("p_text"), s.pill_text)},
        {T(QStringLiteral("Second line colour")), colorButton(QStringLiteral("p_text2"), s.pill_text2)},
        {T(QStringLiteral("Live highlight")), colorButton(QStringLiteral("p_live"), s.pill_live_color)},
        {T(QStringLiteral("Border colour")), colorButton(QStringLiteral("p_border_c"), s.pill_border_color)}};
    for (const auto& [label, wdg] : customRows) {
        f->addRow(label, wdg);
        m_customRows << wdg;
    }
    f->addRow(check(QStringLiteral("p_border"), T(QStringLiteral("Border")), s.pill_border));

    auto spin = [&](const char* name, int lo, int hi, const QString& suffix, int value) {
        auto* sp = new QSpinBox();
        sp->setRange(lo, hi);
        sp->setSuffix(suffix);
        sp->setValue(value);
        reg(QString::fromLatin1(name), sp);
        return sp;
    };
    section(f, T(QStringLiteral("Size and position")));
    auto* radius = spin("p_radius", 0, 30, T(QStringLiteral(" px")), s.pill_radius);
    radius->setSpecialValueText(T(QStringLiteral("0 (square box)")));
    f->addRow(T(QStringLiteral("Corner radius")), radius);
    auto* width = spin("p_width", 0, 900, T(QStringLiteral(" px")), s.pill_width);
    width->setSpecialValueText(T(QStringLiteral("Automatic")));
    f->addRow(T(QStringLiteral("Width")), width);
    const QString hmode = s.pill_height == -1 ? QStringLiteral("full") : (s.pill_height > 0 ? QStringLiteral("custom") : QStringLiteral("auto"));
    auto* hm = combo(QStringLiteral("p_hmode"),
                     {{QStringLiteral("auto"), T(QStringLiteral("Automatic"))}, {QStringLiteral("full"), T(QStringLiteral("Full taskbar height"))},
                      {QStringLiteral("custom"), T(QStringLiteral("Custom"))}},
                     hmode);
    auto* height = spin("p_height", 16, 80, T(QStringLiteral(" px")), s.pill_height > 0 ? s.pill_height : 28);
    auto* row = new QHBoxLayout();
    row->setSpacing(BUTTON_GAP);
    row->addWidget(hm);
    row->addWidget(height);
    f->addRow(T(QStringLiteral("Height")), row);
    auto* offset = spin("p_offset", -400, 1600, T(QStringLiteral(" px left of the tray")), s.taskbar_pill_offset);
    offset->setToolTip(T(QStringLiteral("Extra distance from the tray (or from the widget it docks beside). Negative values move "
                                        "it closer, even over the tray icons (only while \"Place next to other taskbar widgets\" is off).")));
    f->addRow(T(QStringLiteral("Position")), offset);
    section(f, T(QStringLiteral("Text")));
    auto* font = new QDoubleSpinBox();
    font->setRange(7, 28);
    font->setSingleStep(0.5);
    font->setSuffix(T(QStringLiteral(" px")));
    font->setValue(s.pill_font_px);
    reg(QStringLiteral("p_font"), font);
    f->addRow(T(QStringLiteral("Text size (max)")), font);
    f->addRow(check(QStringLiteral("p_autofit"), T(QStringLiteral("Auto-fit text to the pill size")), s.pill_autofit));
    f->addRow(check(QStringLiteral("p_bold"), T(QStringLiteral("First line bold")), s.pill_bold_top));
    f->addRow(T(QStringLiteral("Alignment")),
              combo(QStringLiteral("p_align"), {{QStringLiteral("left"), T(QStringLiteral("Left"))}, {QStringLiteral("center"), T(QStringLiteral("Centre"))}},
                    s.pill_align));
    f->addRow(T(QStringLiteral("Lines")),
              combo(QStringLiteral("p_lines"), {{QStringLiteral("2"), T(QStringLiteral("Two lines"))}, {QStringLiteral("1"), T(QStringLiteral("One line"))}},
                    QString::number(s.pill_lines)));
    section(f, T(QStringLiteral("Lines")));
    auto* preset = new QComboBox();
    preset->addItem(T(QStringLiteral("(custom)")), QVariant());
    const QList<pill::Preset> pre = pill::presets();
    for (int i = 0; i < pre.size(); ++i) preset->addItem(pre[i].label, i);
    reg(QStringLiteral("p_preset"), preset);
    f->addRow(T(QStringLiteral("Layout preset")), preset);
    const std::tuple<const char*, const char*, QString> lines[] = {{"p_top", F1_TR_NOOP("First line"), s.pill_top},
                                                                   {"p_bottom", F1_TR_NOOP("Second line"), s.pill_bottom},
                                                                   {"p_ltop", F1_TR_NOOP("First line (live)"), s.pill_live_top},
                                                                   {"p_lbottom", F1_TR_NOOP("Second line (live)"), s.pill_live_bottom}};
    for (const auto& [name, label, value] : lines) {
        auto* e = new QLineEdit(value);
        reg(QString::fromLatin1(name), e);
        f->addRow(T(QString::fromLatin1(label)), e);
        connect(e, &QLineEdit::textChanged, this, &SettingsForm::updatePreview);
    }
    QStringList toks, help;
    for (const QString& k : pill::tokenNames()) {
        toks << QStringLiteral("{") + k + u'}';
        help << QStringLiteral("{") + k + QStringLiteral("}  ") + pill::tokenExample(k);
    }
    auto* tokens = hintLabel(T(QStringLiteral("Tokens: ")) + toks.join(u' ') + T(QStringLiteral("  (hover for examples)")));
    tokens->setToolTip(help.join(u'\n'));
    f->addRow(tokens);

    connect(preset, &QComboBox::currentIndexChanged, this, [this, preset, pre](int i) {
        const QVariant idx = preset->itemData(i);
        if (!idx.isValid()) return;
        const pill::Preset& p = pre[idx.toInt()];
        qobject_cast<QLineEdit*>(control(QStringLiteral("p_top")))->setText(p.top);
        qobject_cast<QLineEdit*>(control(QStringLiteral("p_bottom")))->setText(p.bottom);
        qobject_cast<QLineEdit*>(control(QStringLiteral("p_ltop")))->setText(p.liveTop);
        qobject_cast<QLineEdit*>(control(QStringLiteral("p_lbottom")))->setText(p.liveBottom);
        auto* l = qobject_cast<QComboBox*>(control(QStringLiteral("p_lines")));
        l->setCurrentIndex(l->findData(p.bottom.isEmpty() ? QStringLiteral("1") : QStringLiteral("2")));
    });
    for (const char* n : {"p_style", "p_hmode", "p_align", "p_lines"})
        connect(qobject_cast<QComboBox*>(control(QString::fromLatin1(n))), &QComboBox::currentIndexChanged, this, &SettingsForm::updatePreview);
    for (const char* n : {"p_bg_op", "p_radius", "p_width", "p_height"})
        connect(qobject_cast<QSpinBox*>(control(QString::fromLatin1(n))), &QSpinBox::valueChanged, this, &SettingsForm::updatePreview);
    connect(font, &QDoubleSpinBox::valueChanged, this, &SettingsForm::updatePreview);
    for (const char* n : {"p_autofit", "p_bold", "p_border"})
        connect(qobject_cast<QCheckBox*>(control(QString::fromLatin1(n))), &QCheckBox::toggled, this, &SettingsForm::updatePreview);
    return w;
}

void SettingsForm::pillValues(Settings& s) const {
    auto cb = [this](const char* n) { return qobject_cast<QCheckBox*>(control(QString::fromLatin1(n)))->isChecked(); };
    auto co = [this](const char* n) { return qobject_cast<QComboBox*>(control(QString::fromLatin1(n)))->currentData().toString(); };
    auto sp = [this](const char* n) { return qobject_cast<QSpinBox*>(control(QString::fromLatin1(n)))->value(); };
    auto le = [this](const char* n) { return qobject_cast<QLineEdit*>(control(QString::fromLatin1(n)))->text(); };
    const QString hmode = co("p_hmode");
    s.taskbar_pill = cb("pill_on");
    s.pill_embed = cb("pill_embed");
    s.pill_auto_dock = cb("pill_dock");
    s.pill_style = co("p_style");
    s.pill_bg = colorOf(QStringLiteral("p_bg"));
    s.pill_bg_opacity = sp("p_bg_op");
    s.pill_text = colorOf(QStringLiteral("p_text"));
    s.pill_text2 = colorOf(QStringLiteral("p_text2"));
    s.pill_live_color = colorOf(QStringLiteral("p_live"));
    s.pill_border = cb("p_border");
    s.pill_border_color = colorOf(QStringLiteral("p_border_c"));
    s.pill_radius = sp("p_radius");
    s.pill_width = sp("p_width");
    s.pill_height = hmode == u"full" ? -1 : (hmode == u"custom" ? sp("p_height") : 0);
    s.taskbar_pill_offset = sp("p_offset");
    s.pill_font_px = qobject_cast<QDoubleSpinBox*>(control(QStringLiteral("p_font")))->value();
    s.pill_autofit = cb("p_autofit");
    s.pill_bold_top = cb("p_bold");
    s.pill_align = co("p_align");
    s.pill_lines = co("p_lines").toInt();
    s.pill_top = le("p_top");
    s.pill_bottom = le("p_bottom");
    s.pill_live_top = le("p_ltop");
    s.pill_live_bottom = le("p_lbottom");
}

void SettingsForm::updatePreview() {
    if (!m_built || !m_preview) return;
    const bool custom = qobject_cast<QComboBox*>(control(QStringLiteral("p_style")))->currentData().toString() == u"custom";
    for (QWidget* w : m_customRows) w->setEnabled(custom);
    control(QStringLiteral("p_height"))->setEnabled(qobject_cast<QComboBox*>(control(QStringLiteral("p_hmode")))->currentData().toString() == u"custom");
    Settings tmp = *m_s;
    pillValues(tmp);
    const pill::State lines = pill::state(m_store->race(), m_store->get(QStringLiteral("live")), tmp, nowSec(), zoneFor(tmp.timezone),
                                          m_store->forecast());
    const PillStyle style = PillStyle::resolve(tmp, m_t);
    const int h = tmp.pill_height > 0 ? tmp.pill_height : (tmp.pill_height == -1 ? 30 : 24);
    const int w = tmp.pill_width ? tmp.pill_width : 190;
    m_preview->setPreview(style, lines, QSize(w, h), tmp.pill_font_px, tmp.pill_autofit, QColor(0x1C, 0x1C, 0x1C));
}

QWidget* SettingsForm::formula1() {
    const Settings& s = *m_s;
    auto* w = new QWidget();
    auto* f = new QFormLayout(w);
    section(f, T(QStringLiteral("Countdown")));
    f->addRow(T(QStringLiteral("Countdown target")),
              combo(QStringLiteral("cd_target"),
                    {{QStringLiteral("race"), T(QStringLiteral("Next race"))}, {QStringLiteral("session"), T(QStringLiteral("Next session"))}},
                    s.countdown_target));
    f->addRow(hintLabel(T(QStringLiteral("Race = always to the Grand Prix. Session = to FP1, FP2, Quali … in turn. Hover for more."))));
    section(f, T(QStringLiteral("Favourites")));
    auto* favDriver = new QComboBox();
    favDriver->setMaxVisibleItems(16);
    favDriver->addItem(T(QStringLiteral("(none)")), QString());
    const QJsonArray drivers = m_store->get(QStringLiteral("drivers")).value(QStringLiteral("rows")).toArray();
    for (const QJsonValue& rv : drivers) {
        const QJsonObject r = rv.toObject();
        const QString code = r.value(QStringLiteral("code")).toString(), team = r.value(QStringLiteral("team")).toString();
        favDriver->addItem(code + QStringLiteral("  ·  ") + r.value(QStringLiteral("name")).toString() +
                               (team.isEmpty() ? QString() : QStringLiteral("  (") + team + u')'),
                           code);
    }
    int i = favDriver->findData(s.favorite_driver);
    if (i < 0 && !s.favorite_driver.isEmpty()) {
        favDriver->addItem(s.favorite_driver, s.favorite_driver);
        i = favDriver->count() - 1;
    }
    favDriver->setCurrentIndex(std::max(0, i));
    reg(QStringLiteral("fav_driver"), favDriver);
    f->addRow(T(QStringLiteral("Favourite driver")), favDriver);
    if (drivers.isEmpty()) f->addRow(hintLabel(T(QStringLiteral("The driver list fills in once the standings have loaded."))));
    auto* favTeam = new QComboBox();
    favTeam->setMaxVisibleItems(16);
    favTeam->addItem(T(QStringLiteral("(none)")), QString());
    for (const QJsonValue& rv : m_store->get(QStringLiteral("constructors")).value(QStringLiteral("rows")).toArray())
        favTeam->addItem(rv[QStringLiteral("name")].toString(), rv[QStringLiteral("team_id")].toString());
    i = favTeam->findData(s.favorite_team);
    if (i < 0 && !s.favorite_team.isEmpty()) {
        favTeam->addItem(s.favorite_team, s.favorite_team);
        i = favTeam->count() - 1;
    }
    favTeam->setCurrentIndex(std::max(0, i));
    reg(QStringLiteral("fav_team"), favTeam);
    f->addRow(T(QStringLiteral("Favourite team")), favTeam);
    auto* teamColors = check(QStringLiteral("team_colors"), T(QStringLiteral("Team colour chips")), s.team_colors);
    // The Python dialog creates this box but never adds it to the page (so it cannot be changed
    // there). Kept the same for parity; the setting still saves its current value.
    teamColors->setParent(w);
    teamColors->hide();
    auto preset = [](const QString& key, const QString& name) {
        const auto [near, weekend, other] = weather::timings(key);
        return std::pair{key, T(QStringLiteral("{name} ({near} · {weekend} · {other})"),
                                {{"name", name}, {"near", weather::fmtMinutes(near)}, {"weekend", weather::fmtMinutes(weekend)},
                                 {"other", weather::fmtMinutes(other)}})};
    };
    section(f, T(QStringLiteral("Weather")));
    auto* wx = combo(QStringLiteral("wx_refresh"),
                     {preset(QStringLiteral("fast"), T(QStringLiteral("Fast"))), preset(QStringLiteral("normal"), T(QStringLiteral("Normal"))),
                      preset(QStringLiteral("slow"), T(QStringLiteral("Slow"))), {QStringLiteral("custom"), T(QStringLiteral("Custom…"))},
                      {QStringLiteral("off"), T(QStringLiteral("Off (no forecast)"))}},
                     s.weather_refresh);
    wx->setToolTip(T(QStringLiteral("How often the weather forecast is downloaded from Open-Meteo: around a session (3 h before until it "
                                    "ends) · during the race weekend · the rest of the time.\nLive track weather during sessions is "
                                    "not affected.")));
    f->addRow(T(QStringLiteral("Weather updates")), wx);
    f->addRow(hintLabel(T(QStringLiteral("The three times: close to a session · rest of the race weekend · other days."))));
    auto* row = new QFormLayout();
    row->setContentsMargins(0, 0, 0, 0);
    const QString labels[] = {T(QStringLiteral("around sessions")), T(QStringLiteral("weekend")), T(QStringLiteral("otherwise"))};
    for (int k = 0; k < 3; ++k) {
        auto* sp = new QSpinBox();
        sp->setRange(5, 1440);
        sp->setSingleStep(5);
        sp->setSuffix(QStringLiteral(" ") + T(QStringLiteral("min")));
        sp->setValue(s.weather_custom.at(k).toInt());
        sp->setToolTip(T(QStringLiteral("Minutes between forecast updates: {when}."), {{"when", labels[k]}}));
        m_wxCustom << sp;
        row->addRow(labels[k], sp);
    }
    m_wxCustomRow = new QWidget();
    m_wxCustomRow->setLayout(row);
    f->addRow(m_wxCustomRow);
    connect(wx, &QComboBox::currentIndexChanged, this, [this, wx] { m_wxCustomRow->setVisible(wx->currentData().toString() == u"custom"); });
    m_wxCustomRow->setVisible(s.weather_refresh == u"custom");
    section(f, T(QStringLiteral("Spoilers")));
    f->addRow(check(QStringLiteral("spoiler"), T(QStringLiteral("Spoiler-free mode (hide results until I've watched)")), s.spoiler_free));

    section(f, T(QStringLiteral("Notifications")));
    f->addRow(check(QStringLiteral("n_race"), T(QStringLiteral("Before the race")), s.notify_race));
    f->addRow(check(QStringLiteral("n_quali"), T(QStringLiteral("Before qualifying")), s.notify_quali));
    f->addRow(check(QStringLiteral("n_sprint"), T(QStringLiteral("Before the sprint")), s.notify_sprint));
    f->addRow(check(QStringLiteral("n_results"), T(QStringLiteral("Results (top 3) after qualifying, sprint and race")), s.notify_results));
    auto* lead = new QSpinBox();
    lead->setRange(0, 120);
    lead->setSuffix(T(QStringLiteral(" min")));
    lead->setValue(s.notify_lead_min);
    reg(QStringLiteral("lead"), lead);
    f->addRow(T(QStringLiteral("Lead time")), lead);

    section(f, T(QStringLiteral("Session-time corrections")));
    f->addRow(hintLabel(T(QStringLiteral("Only needed if a delay isn't picked up automatically. Resets next round."))));
    const Race* race = m_store->race();
    const QJsonObject offs = (race && s.session_offsets.value(QStringLiteral("round_key")).toString() == roundKey(race))
                                 ? s.session_offsets
                                 : QJsonObject();
    if (!race) {
        f->addRow(hintLabel(T(QStringLiteral("No upcoming race loaded."))));
    } else {
        for (const Session& sess : race->rawSessions) {
            auto* sp = new QSpinBox();
            sp->setRange(-720, 720);
            sp->setSuffix(T(QStringLiteral(" min")));
            sp->setValue(offs.value(sess.id).toInt());
            m_offsets.insert(sess.id, sp);
            f->addRow(sessionName(sess.id), sp);
        }
    }
    return w;
}

QWidget* SettingsForm::live() {
    const Settings& s = *m_s;
    auto* w = new QWidget();
    auto* f = new QFormLayout(w);
    const QString mode = (s.openf1_plan == u"sponsor" && s.live_source == u"openf1") ? QStringLiteral("sponsor")
                         : s.live_source == u"f1_feed"                               ? QStringLiteral("combo")
                                                                                     : QStringLiteral("free");
    liveMode = combo(QStringLiteral("live_mode"),
                     {{QStringLiteral("free"), T(QStringLiteral("OpenF1 Free · results after each session"))},
                      {QStringLiteral("combo"), T(QStringLiteral("OpenF1 Free + F1 live stream (experimental)"))},
                      {QStringLiteral("sponsor"), T(QStringLiteral("OpenF1 Sponsor · live during sessions (account)"))}},
                     mode);
    f->addRow(T(QStringLiteral("Live data")), liveMode);
    auto* liveHint = hintLabel(QString());
    f->addRow(liveHint);
    section(f, T(QStringLiteral("OpenF1 account")));
    user = new QLineEdit(s.openf1_username);
    user->setPlaceholderText(T(QStringLiteral("you@example.com")));
    reg(QStringLiteral("user"), user);
    f->addRow(T(QStringLiteral("OpenF1 username")), user);
    pw = new QLineEdit();
    pw->setEchoMode(QLineEdit::Password);
    const bool has = !s.openf1_username.isEmpty() && m_creds.get(s.openf1_username).has_value();
    pw->setPlaceholderText(has ? T(QStringLiteral("•••••••• (stored)")) : T(QStringLiteral("password")));
    reg(QStringLiteral("pw"), pw);
    f->addRow(T(QStringLiteral("OpenF1 password")), pw);
    auto* forget = new QPushButton(T(QStringLiteral("Forget stored password")));
    forget->setToolTip(T(QStringLiteral("Remove the password from Windows Credential Manager.")));
    connect(forget, &QPushButton::clicked, this, [this] {
        const QString u = user->text().trimmed();
        m_creds.remove(u.isEmpty() ? m_s->openf1_username : u);
        pw->clear();
        pw->setPlaceholderText(T(QStringLiteral("password")));
    });
    f->addRow(forget);
    auto modeChanged = [this, liveHint, forget] {
        const QString m = liveMode->currentData().toString();
        for (QWidget* x : {static_cast<QWidget*>(user), static_cast<QWidget*>(pw), static_cast<QWidget*>(forget)}) x->setEnabled(m == u"sponsor");
        if (m == u"free") liveHint->setText(T(QStringLiteral("No account needed. Live tab shows final results ~20–30 min after each session.")));
        else if (m == u"combo")
            liveHint->setText(T(QStringLiteral("Live during sessions via F1's unofficial stream, OpenF1 results after. May break anytime.")));
        else liveHint->setText(T(QStringLiteral("Official live timing during sessions. Needs a paid OpenF1 account below.")));
    };
    connect(liveMode, &QComboBox::currentIndexChanged, this, modeChanged);
    modeChanged();
    section(f, T(QStringLiteral("Match your stream")));
    auto* delay = new QSpinBox();
    delay->setRange(0, MAX_LIVE_DELAY_S);
    delay->setSingleStep(5);
    delay->setSuffix(T(QStringLiteral(" s")));
    delay->setSpecialValueText(T(QStringLiteral("Off")));
    delay->setValue(s.live_delay_s);
    reg(QStringLiteral("live_delay"), delay);
    f->addRow(T(QStringLiteral("Live delay")), delay);
    f->addRow(hintLabel(T(QStringLiteral("Delays live timing to line up with the TV or stream you are watching."))));
    section(f, T(QStringLiteral("Troubleshooting")));
    f->addRow(check(QStringLiteral("debug"), T(QStringLiteral("Debug: force Grid and Live tabs")), s.debug_force_tabs));
    return w;
}

namespace {
// What the app keeps in its cache folder, in bytes.
struct Usage {
    qint64 cache = 0, archive = 0, logs = 0, other = 0;
    qint64 total() const { return cache + archive + logs + other; }
};

Usage storageUsage() {
    Usage u;
    const QString root = paths::cacheDir(), archive = QDir::cleanPath(paths::archiveDir());
    QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo fi(it.next());
        const QString name = fi.fileName();
        if (QDir::cleanPath(fi.absolutePath()) == archive) u.archive += fi.size();
        else if (name == u"cache.json") u.cache += fi.size();
        else if (name.startsWith(u"f1") && name.contains(u".log")) u.logs += fi.size();
        else u.other += fi.size();
    }
    return u;
}

QString sizeText(qint64 bytes) { return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat); }
}  // namespace

QWidget* SettingsForm::about() {
    auto* w = new QWidget();
    auto* v = new QVBoxLayout(w);
    auto* lab = new QLabel(T(QStringLiteral(
                               "<b>{app_title}</b> {version}<br>F1 schedule, countdowns, live timing and standings for Windows.<br><br>"
                               "Inspired by the <a href='https://noctalia.dev/plugins/community/f1'>Noctalia F1 plugin</a> (gcap0n1, MIT)."
                               "<br>Data: Jolpica-F1 · OpenF1. Weather data by <a href='https://open-meteo.com/'>Open-Meteo.com</a> "
                               "(CC BY 4.0). Circuits: bacinger/f1-circuits.<br><br><span style='color:#8F8F9E'>Unofficial · not "
                               "affiliated with Formula 1. Full credits in THIRD_PARTY_NOTICES.md.</span>"),
                             {{"app_title", QStringLiteral(F1_APP_TITLE)}, {"version", QStringLiteral(F1_VERSION)}}));
    lab->setWordWrap(true);
    lab->setTextFormat(Qt::RichText);
    lab->setOpenExternalLinks(true);
    v->addWidget(lab);

    // Data on this PC: how much the cache folder holds, and the saved rounds.
    auto* form = new QFormLayout();
    section(form, T(QStringLiteral("Data on this PC")));
    auto* cacheL = new QLabel(), *archiveL = new QLabel(), *logsL = new QLabel(), *totalL = new QLabel();
    auto refresh = [cacheL, archiveL, logsL, totalL] {
        const Usage u = storageUsage();
        cacheL->setText(sizeText(u.cache));
        archiveL->setText(sizeText(u.archive));
        logsL->setText(sizeText(u.logs));
        totalL->setText(QStringLiteral("<b>%1</b>").arg(sizeText(u.total())));
    };
    refresh();
    archiveL->setToolTip(T(QStringLiteral("Finished rounds (standings, race, qualifying, sprint) kept so they open without "
                                          "downloading again, also after the season is over.")));
    form->addRow(T(QStringLiteral("Latest data")), cacheL);
    form->addRow(T(QStringLiteral("Saved rounds")), archiveL);
    form->addRow(T(QStringLiteral("Logs")), logsL);
    form->addRow(T(QStringLiteral("Total")), totalL);
    auto* buttons = new QHBoxLayout();
    buttons->setSpacing(BUTTON_GAP);
    auto* open = new QPushButton(T(QStringLiteral("Open data folder")));
    connect(open, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(paths::cacheDir())); });
    auto* clear = new QPushButton(T(QStringLiteral("Delete saved rounds")));
    clear->setToolTip(T(QStringLiteral("They download again when you pick them.")));
    connect(clear, &QPushButton::clicked, this, [this, refresh] {
        Hold hold(this);
        if (QMessageBox::question(this, T(QStringLiteral("Delete saved rounds")),
                                  T(QStringLiteral("Delete the saved rounds from this PC? They download again when you pick them.")))
            != QMessageBox::Yes)
            return;
        Archive::clear(paths::archiveDir());
        refresh();
    });
    buttons->addWidget(open);
    buttons->addWidget(clear);
    buttons->addStretch(1);
    form->addRow(buttons);

    // The last answer of each data source since the app started.
    section(form, T(QStringLiteral("Data sources")));
    const QJsonObject sources = m_store ? m_store->sources : QJsonObject();
    const Zone zone = zoneFor(m_s->timezone);
    const bool twelve = m_s->time_format == u"12h";
    for (const char* n : {"Jolpica", "OpenF1", "F1 live timing", "Open-Meteo"}) {
        const QString name = QString::fromLatin1(n);
        const QJsonObject st = sources.value(name).toObject();
        const qint64 okAt = static_cast<qint64>(st.value(QStringLiteral("ok_at")).toDouble());
        const qint64 errAt = static_cast<qint64>(st.value(QStringLiteral("error_at")).toDouble());
        QString text;
        QString color = QStringLiteral("#8F8F9E");
        if (!okAt && !errAt) {
            text = T(QStringLiteral("not asked yet"));
        } else if (errAt > okAt) {
            text = T(QStringLiteral("{problem} · {when}"),
                     {{"problem", ui::problemText(st.value(QStringLiteral("status")).toInt())}, {"when", fmtClockTime(errAt, zone, twelve)}});
            if (okAt) text += T(QStringLiteral(" (last OK {when})"), {{"when", fmtClockTime(okAt, zone, twelve)}});
            color = QStringLiteral("#E5484D");
        } else {
            text = T(QStringLiteral("OK · {when}"), {{"when", fmtClockTime(okAt, zone, twelve)}});
            if (errAt) text += T(QStringLiteral(" (error {code} at {when})"),
                                 {{"code", QString::number(st.value(QStringLiteral("status")).toInt())}, {"when", fmtClockTime(errAt, zone, twelve)}});
            color = QStringLiteral("#46A758");
        }
        auto* l = new QLabel(QStringLiteral("<span style='color:%1'>●</span> %2").arg(color, text.toHtmlEscaped()));
        if (errAt) l->setToolTip(st.value(QStringLiteral("url")).toString());
        form->addRow(name, l);
    }
    v->addLayout(form);
    v->addStretch(1);
    return w;
}

// â”€â”€ actions â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€

void SettingsForm::setAccent(const QString& c) {
    m_accent = QColor::fromString(c).name().toUpper();
    auto* b = qobject_cast<QPushButton*>(control(QStringLiteral("accent_btn")));
    b->setText(m_accent);
    const QString fg = QColor::fromString(c).lightnessF() > 0.55 ? QStringLiteral("#262C67") : QStringLiteral("#FFFFFF");
    b->setStyleSheet(QStringLiteral("background:%1; color:%2; border:none;").arg(m_accent, fg));
}

void SettingsForm::exportSettings() {
    const QString start = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                              .filePath(QStringLiteral("F1DockTimers-settings.json"));
    Hold hold(this);
    const QString path = QFileDialog::getSaveFileName(this, T(QStringLiteral("Export settings")), start, QStringLiteral("Settings (*.json)"));
    if (path.isEmpty()) return;
    QString err;
    if (!m_s->exportTo(path, &err)) {
        QMessageBox::warning(this, T(QStringLiteral("Export settings")), T(QStringLiteral("Could not write the file:\n{e}"), {{"e", err}}));
        return;
    }
    QMessageBox::information(this, T(QStringLiteral("Export settings")),
                             T(QStringLiteral("Settings exported. Passwords are not included; window positions stay on this PC.")));
}

void SettingsForm::importSettings() {
    Hold hold(this);
    const QString path = QFileDialog::getOpenFileName(this, T(QStringLiteral("Import settings")),
                                                      QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
                                                      QStringLiteral("Settings (*.json)"));
    if (path.isEmpty()) return;
    QString err;
    const auto changed = m_s->importFrom(path, &err);
    if (!changed) {
        QMessageBox::warning(this, T(QStringLiteral("Import settings")), err);
        return;
    }
    m_save();
    QMessageBox::information(this, T(QStringLiteral("Import settings")),
                             changed->size() == 1
                                 ? T(QStringLiteral("Imported and applied (1 setting changed). Settings will reopen with the new values."))
                                 : T(QStringLiteral("Imported and applied ({count} settings changed). Settings will reopen with the new values."),
                                     {{"count", QString::number(changed->size())}}));
    m_dirty = false;   // the form is built again from the imported values
    Q_EMIT applied();
    Q_EMIT reopenRequested();
}

void SettingsForm::save() {
    Settings& s = *m_s;
    auto cb = [this](const char* n) { return qobject_cast<QCheckBox*>(control(QString::fromLatin1(n)))->isChecked(); };
    auto co = [this](const char* n) { return qobject_cast<QComboBox*>(control(QString::fromLatin1(n)))->currentData().toString(); };
    auto sp = [this](const char* n) { return qobject_cast<QSpinBox*>(control(QString::fromLatin1(n)))->value(); };
    auto ds = [this](const char* n) { return qobject_cast<QDoubleSpinBox*>(control(QString::fromLatin1(n)))->value(); };
    s.start_with_windows = cb("start_win");
    s.start_minimized = cb("start_min");
    s.check_updates = cb("auto_update");
    s.widget_enabled = cb("widget_on");
    pillValues(s);
    s.default_tab = co("default_tab");
    s.time_format = co("time_fmt");
    s.timezone = co("tz").isEmpty() ? QStringLiteral("auto") : co("tz");
    s.units = co("units").isEmpty() ? QStringLiteral("metric") : co("units");
    s.language = co("lang").isEmpty() ? QStringLiteral("auto") : co("lang");
    s.schedule_refresh_h = ds("sched_h");
    s.standings_refresh_h = ds("stand_h");
    s.accent = m_accent;
    s.font_family = co("font_fam");
    s.font_scale = sp("font_scale");
    s.ui_scale = sp("ui_scale");
    s.popup_opacity = sp("pop_op");
    s.widget_opacity = sp("wid_op");
    s.animations = cb("anim");
    s.widget_always_on_top = cb("on_top");
    s.widget_click_through = cb("click_through");
    s.widget_locked = cb("locked");
    s.widget_remember_position = cb("remember");
    s.widget_double_click = co("dbl");
    s.countdown_target = co("cd_target");
    s.favorite_driver = co("fav_driver");
    s.favorite_team = co("fav_team");
    s.team_colors = cb("team_colors");
    s.weather_refresh = co("wx_refresh").isEmpty() ? QStringLiteral("normal") : co("wx_refresh");
    s.weather_custom = QJsonArray{m_wxCustom[0]->value(), m_wxCustom[1]->value(), m_wxCustom[2]->value()};
    s.notify_race = cb("n_race");
    s.notify_quali = cb("n_quali");
    s.notify_sprint = cb("n_sprint");
    s.notify_lead_min = sp("lead");
    s.notify_results = cb("n_results");
    if (cb("spoiler") && !s.spoiler_free)   // turning it on hides only what comes next
        s.spoiler_revealed_at = QDateTime::currentMSecsSinceEpoch() / 1000.0;
    s.spoiler_free = cb("spoiler");
    if (const Race* race = m_store->race(); race && !m_offsets.isEmpty()) {
        QJsonObject offs;
        for (auto it = m_offsets.begin(); it != m_offsets.end(); ++it)
            if (it.value()->value()) offs.insert(it.key(), it.value()->value());
        if (!offs.isEmpty()) offs.insert(QStringLiteral("round_key"), roundKey(race));
        s.session_offsets = offs;
    }
    const QString m = liveMode->currentData().toString();
    s.live_source = m == u"combo" ? QStringLiteral("f1_feed") : QStringLiteral("openf1");
    s.openf1_plan = m == u"sponsor" ? QStringLiteral("sponsor") : QStringLiteral("free");
    s.live_delay_s = sp("live_delay");
    const QString u = user->text().trimmed();
    if (u != s.openf1_username && !s.openf1_username.isEmpty() && pw->text().isEmpty()) m_creds.remove(s.openf1_username);
    s.openf1_username = u;
    if (!u.isEmpty() && !pw->text().isEmpty() && !m_creds.set(u, pw->text())) {
        Hold hold(this);
        QMessageBox::warning(this, T(QStringLiteral("OpenF1")), T(QStringLiteral("Could not store the password in Windows Credential Manager.")));
    }
    {
        const QSignalBlocker quiet(pw);
        pw->clear();
    }
    s.debug_force_tabs = cb("debug");
    s.load_older_rounds = cb("older_rounds");
    s.clamp();
    m_save();
    m_dirty = false;
    Q_EMIT applied();
}

// ── dialog ───────────────────────────────────────────────────────────────────

SettingsDialog::SettingsDialog(Settings* settings, DataStore* store, const Theme& theme, std::function<void()> save,
                               CredentialStore creds, QWidget* parent, int page)
    : QDialog(parent) {
    setWindowTitle(T(QStringLiteral("{app_title} · Settings"), {{"app_title", QStringLiteral(F1_APP_TITLE)}}));
    setStyleSheet(dialogStylesheet(theme));
    resize(560, 660);
    auto* root = new QVBoxLayout(this);
    form = new SettingsForm(settings, store, theme, std::move(save), std::move(creds), page, false);
    liveMode = form->liveMode;
    user = form->user;
    pw = form->pw;
    auto* pills = new QHBoxLayout();
    pills->setSpacing(theme.px(2));
    QList<PillButton*> buttons;
    const QList<SettingsPage> pages = settingsPages();
    for (int i = 0; i < pages.size(); ++i) {
        auto* b = new PillButton(pages[i].label, theme, i == form->page());
        connect(b, &PillButton::clicked, form, [this, i] { form->setPage(i); });
        pills->addWidget(b);
        buttons << b;
    }
    pills->addStretch(1);
    root->addLayout(pills);
    connect(form, &SettingsForm::pageChanged, this, [buttons](int i) {
        for (int n = 0; n < buttons.size(); ++n) buttons[n]->setSelected(n == i);
    });
    auto* sa = new QScrollArea();
    sa->setWidgetResizable(true);
    sa->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sa->setWidget(form);
    root->addWidget(sa, 1);
    connect(form, &SettingsForm::applied, this, &SettingsDialog::applied);
    connect(form, &SettingsForm::refreshRequested, this, &SettingsDialog::refreshRequested);
    connect(form, &SettingsForm::clearCacheRequested, this, &SettingsDialog::clearCacheRequested);
    connect(form, &SettingsForm::checkUpdatesRequested, this, &SettingsDialog::checkUpdatesRequested);
    connect(form, &SettingsForm::reopenRequested, this, [this] {
        accept();
        Q_EMIT reopenRequested();
    });
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Save)->setDefault(true);
    connect(bb, &QDialogButtonBox::accepted, this, &SettingsDialog::saveAndClose);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(bb);
}

void SettingsDialog::saveAndClose() {
    form->save();
    accept();
}

}  // namespace f1::ui
