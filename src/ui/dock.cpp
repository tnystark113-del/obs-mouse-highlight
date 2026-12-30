/*
 * src/ui/dock.cpp
 * Qt 6 control dock.  Compiled ONLY when MH_WITH_QT is defined.
 *
 * The dock widget is a plain QWidget: obs_frontend_add_dock_by_id() wraps it in
 * OBS's own dock (passing a QDockWidget would nest docks).  No Q_OBJECT, so no
 * moc step is required - all connections use lambdas.
 *
 * Runs on the UI thread only.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifdef MH_WITH_QT

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/base.h>

#include <QCheckBox>
#include <QComboBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <cctype>
#include <string>
#include <vector>

#include "../actions/actions.h"
#include "../actions/frontend_init.h"
#include "../config/presets.h"

namespace {

QWidget *s_panel = nullptr;

class MhPanel : public QWidget {
public:
    explicit MhPanel(QWidget *parent = nullptr) : QWidget(parent) {
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(8, 8, 8, 8);

        /* Modules */
        auto *mods = new QGroupBox(QString::fromUtf8(obs_module_text("Dock.Modules")), this);
        auto *ml = new QVBoxLayout(mods);
        addToggle(ml, "master_enabled", "Dock.MasterEnabled");
        addToggle(ml, "spotlight_enabled", "Dock.Spotlight");
        addToggle(ml, "ripple_enabled", "Dock.Ripple");
        addToggle(ml, "osd_enabled", "Dock.Osd");
        root->addWidget(mods);

        /* Presets */
        auto *pre = new QGroupBox(QString::fromUtf8(obs_module_text("Dock.Presets")), this);
        auto *pl = new QHBoxLayout(pre);
        auto *combo = new QComboBox(pre);
        for (const auto &n : Presets::names())
            combo->addItem(QString::fromUtf8(obs_module_text((std::string("Preset.") + n).c_str())),
                           QString::fromStdString(n));
        auto *apply = new QPushButton(QString::fromUtf8(obs_module_text("Dock.Apply")), pre);
        pl->addWidget(combo, 1);
        pl->addWidget(apply);
        QObject::connect(apply, &QPushButton::clicked, this, [combo] {
            Actions::applyPresetEverywhere(combo->currentData().toString().toStdString());
        });
        root->addWidget(pre);

        /* Annotation */
        auto *an = new QGroupBox(QString::fromUtf8(obs_module_text("Dock.Annotation")), this);
        auto *al = new QVBoxLayout(an);
        auto *tool = new QComboBox(an);
        const char *tools[] = {"Pen", "Highlighter", "Line", "Arrow", "Rect", "Ellipse"};
        for (const char *t : tools)
            tool->addItem(QString::fromUtf8(obs_module_text((std::string("Value.tool_") + lower(t)).c_str())),
                          QString::fromLatin1(t));
        QObject::connect(tool, &QComboBox::currentIndexChanged, this, [tool](int) {
            Actions::annotationSetTool(tool->currentData().toString().toUtf8().constData());
        });
        al->addWidget(tool);

        auto *toggle = new QPushButton(QString::fromUtf8(obs_module_text("Dock.AnnotToggle")), an);
        toggle->setCheckable(true);
        QObject::connect(toggle, &QPushButton::clicked, this, [] { Actions::annotationToggle(); });
        annotToggle_ = toggle;
        al->addWidget(toggle);

        auto *row = new QHBoxLayout();
        row->addWidget(button(an, "Dock.Undo", [] { Actions::annotationUndo(); }));
        row->addWidget(button(an, "Dock.Redo", [] { Actions::annotationRedo(); }));
        row->addWidget(button(an, "Dock.Clear", [] { Actions::annotationClear(); }));
        al->addLayout(row);
        al->addWidget(button(an, "Dock.Save", [] { Actions::annotationSaveAll(); }));
        root->addWidget(an);
        root->addStretch(1);

        /* Keep the check boxes in sync with property edits / hotkeys. */
        auto *timer = new QTimer(this);
        QObject::connect(timer, &QTimer::timeout, this, [this] { refresh(); });
        timer->start(1000);
        refresh();
    }

private:
    static std::string lower(const char *s) {
        std::string r(s);
        for (auto &c : r)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return r;
    }

    template <class F> QPushButton *button(QWidget *parent, const char *textKey, F fn) {
        auto *b = new QPushButton(QString::fromUtf8(obs_module_text(textKey)), parent);
        QObject::connect(b, &QPushButton::clicked, this, fn);
        return b;
    }

    void addToggle(QVBoxLayout *layout, const char *settingKey, const char *textKey) {
        auto *cb = new QCheckBox(QString::fromUtf8(obs_module_text(textKey)), this);
        QObject::connect(cb, &QCheckBox::toggled, this, [settingKey](bool on) {
            Actions::setBoolEverywhere(settingKey, on);
        });
        toggles_.push_back({cb, settingKey});
        layout->addWidget(cb);
    }

    void refresh() {
        for (const auto &t : toggles_) {
            QSignalBlocker block(t.box);
            t.box->setChecked(Actions::readBool(t.key, true));
        }
        if (annotToggle_) {
            QSignalBlocker block(annotToggle_);
            annotToggle_->setChecked(Actions::annotationAnyActive());
        }
    }

    struct Toggle { QCheckBox *box; const char *key; };
    std::vector<Toggle> toggles_;
    QPushButton *annotToggle_ = nullptr;
};

} // namespace

void mh_dock_init(void) {
    if (s_panel)
        return;
    auto *panel = new MhPanel();
    if (obs_frontend_add_dock_by_id("mouse-highlight-dock", obs_module_text("DockTitle"), panel)) {
        s_panel = panel; /* now owned by OBS */
        blog(LOG_INFO, "[mouse-highlight] dock added");
    } else {
        blog(LOG_WARNING, "[mouse-highlight] could not add the dock");
        delete panel;
    }
}

void mh_dock_shutdown(void) {
    s_panel = nullptr; /* OBS destroys the widget with the main window */
}

#endif /* MH_WITH_QT */
