#include <QVariant>
#include <QDockWidget>
#include <QEvent>
#include <QLocale>
#include <QSplitterHandle>
/******************************************************************************
    Copyright (C) 2023 by Lain Bailey <lain@obsproject.com>
                          Zachary Lund <admin@computerquip.com>
                          Philippe Groarke <philippe.groarke@gmail.com>

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
******************************************************************************/

#include "OBSBasic.hpp"
#include "OBSProjector.hpp"

#include <utility/AndroidMenuPos.hpp>
#include <utility/display-helpers.hpp>
#include <utility/QuickTransition.hpp>

#include <qt-wrappers.hpp>
#include <slider-ignorewheel.hpp>

#include <QScopedValueRollback>
#include <QWidget>
#include <QList>
#include <QTimer>
#include <QSplitter>
#include <QLabel>
#include <QToolTip>

#include <utility>

void OBSBasic::CreateProgramDisplay()
{
	program = new OBSQTDisplay(programWidget);

	program->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(program.data(), &QWidget::customContextMenuRequested, this, &OBSBasic::ProgramViewContextMenuRequested);

	auto displayResize = [this, display = program]() {
		if (!display || display != program || !IsPreviewProgramMode())
			return;

		struct obs_video_info ovi;

		if (obs_get_video_info(&ovi)) {
			ResizeProgram(ovi.base_width, ovi.base_height);
		}
	};

	connect(program.data(), &OBSQTDisplay::DisplayResized, this, displayResize);

	auto addDisplay = [this](OBSQTDisplay *window) {
		if (window != program || !IsPreviewProgramMode() || !window->GetDisplay())
			return;

		struct obs_video_info ovi;
		if (obs_get_video_info(&ovi)) {
			ResizeProgram(ovi.base_width, ovi.base_height);
		}
		obs_display_add_draw_callback(window->GetDisplay(), OBSBasic::RenderProgram, this);
	};

	connect(program.data(), &OBSQTDisplay::DisplayCreated, this, addDisplay);

	program->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

#define T_BAR_PRECISION 1024
#define T_BAR_PRECISION_F ((float)T_BAR_PRECISION)
#define T_BAR_CLAMP (T_BAR_PRECISION / 10)

void OBSBasic::CreateProgramOptions()
{
	programOptions = new QWidget();
	QVBoxLayout *layout = new QVBoxLayout();
	layout->setSpacing(4);

	QPushButton *configTransitions = new QPushButton();
	configTransitions->setProperty("class", "icon-dots-vert");
#ifdef __ANDROID__
	configTransitions->setMinimumSize(36, 36);
#endif

	QHBoxLayout *mainButtonLayout = new QHBoxLayout();
	mainButtonLayout->setSpacing(2);

	transitionButton = new QPushButton(QTStr("Transition"));
	transitionButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

	QHBoxLayout *quickTransitionsLayout = new QHBoxLayout();
	quickTransitionsLayout->setSpacing(2);

	QPushButton *addQuickTransition = new QPushButton();
	addQuickTransition->setProperty("class", "icon-plus");
#ifdef __ANDROID__
	addQuickTransition->setMinimumSize(36, 36);
#endif

	QLabel *quickTransitionsLabel = new QLabel(QTStr("QuickTransitions"));
	quickTransitionsLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

	quickTransitionsLayout->addWidget(quickTransitionsLabel);
	quickTransitionsLayout->addWidget(addQuickTransition);

	mainButtonLayout->addWidget(transitionButton);
	mainButtonLayout->addWidget(configTransitions);

	tBar = new SliderIgnoreClick(Qt::Horizontal);
	tBar->setMinimum(0);
	tBar->setMaximum(T_BAR_PRECISION - 1);

	tBar->setProperty("class", "slider-tbar");

	connect(tBar, &QSlider::valueChanged, this, &OBSBasic::TBarChanged);
	connect(tBar, &QSlider::sliderReleased, this, &OBSBasic::TBarReleased);

	layout->addStretch(0);
	layout->addLayout(mainButtonLayout);
	layout->addLayout(quickTransitionsLayout);
	layout->addWidget(tBar);
	layout->addStretch(0);

	programOptions->setLayout(layout);

	auto onAdd = [this, addQuickTransition]() {
		QScopedPointer<QMenu> menu(CreateTransitionMenu(this, nullptr));
		menu->exec(OBSMenuPos(OBSMenuPosBelow(addQuickTransition)));
	};

	auto onConfig = [this, configTransitions]() {
		QMenu menu(this);
		QAction *action;

		auto toggleEditProperties = [this]() {
			editPropertiesMode = !editPropertiesMode;

			OBSSource actualScene = OBSGetStrongRef(programScene);
			if (actualScene) {
				TransitionToScene(actualScene, true);
			}
		};

		auto toggleSwapScenesMode = [this]() {
			swapScenesMode = !swapScenesMode;
		};

		auto toggleSceneDuplication = [this]() {
			sceneDuplicationMode = !sceneDuplicationMode;

			OBSSource actualScene = OBSGetStrongRef(programScene);
			if (actualScene) {
				TransitionToScene(actualScene, true);
			}
		};

		auto showToolTip = [&]() {
			QAction *act = menu.activeAction();
			if (act)
				QToolTip::showText(QCursor::pos(), act->toolTip(), &menu, menu.actionGeometry(act));
		};

		action = menu.addAction(QTStr("QuickTransitions.DuplicateScene"));
		action->setToolTip(QTStr("QuickTransitions.DuplicateSceneTT"));
		action->setCheckable(true);
		action->setChecked(sceneDuplicationMode);
		connect(action, &QAction::triggered, this, toggleSceneDuplication);
		connect(action, &QAction::hovered, action, showToolTip);

		action = menu.addAction(QTStr("QuickTransitions.EditProperties"));
		action->setToolTip(QTStr("QuickTransitions.EditPropertiesTT"));
		action->setCheckable(true);
		action->setChecked(editPropertiesMode);
		action->setEnabled(sceneDuplicationMode);
		connect(action, &QAction::triggered, this, toggleEditProperties);
		connect(action, &QAction::hovered, action, showToolTip);

		action = menu.addAction(QTStr("QuickTransitions.SwapScenes"));
		action->setToolTip(QTStr("QuickTransitions.SwapScenesTT"));
		action->setCheckable(true);
		action->setChecked(swapScenesMode);
		connect(action, &QAction::triggered, this, toggleSwapScenesMode);
		connect(action, &QAction::hovered, action, showToolTip);

		menu.addSeparator();
		auto togglePortraitLayout = [this]() {
			const bool next =
				!config_get_bool(App()->GetUserConfig(), "BasicWindow", "StudioPortraitLayout");
			config_set_bool(App()->GetUserConfig(), "BasicWindow", "StudioPortraitLayout", next);
			ResetUI();
		};
		action = menu.addAction(QTStr("Basic.Settings.General.StudioPortraitLayout"));
		action->setCheckable(true);
#ifdef __ANDROID__
		const bool phoneForced = !androidRegularDockLayout.isEmpty();
		action->setChecked(phoneForced ||
				   config_get_bool(App()->GetUserConfig(), "BasicWindow", "StudioPortraitLayout"));
		action->setEnabled(!phoneForced);
#else
		action->setChecked(config_get_bool(App()->GetUserConfig(), "BasicWindow", "StudioPortraitLayout"));
#endif
		connect(action, &QAction::triggered, this, togglePortraitLayout);

		menu.exec(OBSMenuPos(OBSMenuPosBelow(configTransitions)));
	};

	connect(transitionButton.data(), &QAbstractButton::clicked, this, &OBSBasic::TransitionClicked);
	connect(addQuickTransition, &QAbstractButton::clicked, this, onAdd);
	connect(configTransitions, &QAbstractButton::clicked, this, onConfig);
}

void OBSBasic::TogglePreviewProgramMode()
{
	SetPreviewProgramMode(!pendingStudioMode.value_or(IsPreviewProgramMode()));
}

void OBSBasic::SetPreviewProgramMode(bool enabled)
{
	pendingStudioMode = enabled;
	if (changingStudioMode)
		return;

	// Qt may deliver another click while a mode change is waiting on Android UI work.
	const QScopedValueRollback guard(changingStudioMode, true);
	while (auto requested = std::exchange(pendingStudioMode, std::nullopt)) {
		if (!isClosing() && IsPreviewProgramMode() != *requested)
			ApplyPreviewProgramMode(*requested);
	}
}


// VSTUDIO_ASPECT_HELPER: keeps format selector (16:9 / 9:16) metadata without crashing Android secondary display
static void vstudioApplyCanvasAspect(QWidget *w, bool shortsMode) {
    if (!w) return;
    w->setProperty("vstudioAspect", shortsMode ? "9:16" : "16:9");
}





#include <QTimer>
#include <QLayout>
#include <QSplitter>
#include <QLabel>



namespace {
class VStudioLockFilter final : public QObject {
public:
	VStudioLockFilter(QSplitter *sp, QWidget *root, bool studioMode, QObject *parent = nullptr)
		: QObject(parent), m_sp(sp), m_root(root), m_studio(studioMode) {}

	void applyNow() {
		if (!m_sp || !m_root)
			return;
		m_sp->setChildrenCollapsible(false);
		for (int i = 0; i < m_sp->count(); ++i) {
			if (auto *h = m_sp->handle(i)) {
				h->setEnabled(false);
				h->setAttribute(Qt::WA_TransparentForMouseEvents, true);
			}
		}
		const int w = m_sp->width() > 0 ? m_sp->width() : m_root->width();
		if (w < 300)
			return;
		const int n = m_sp->count();
		QList<int> sz;
		if (!m_studio) {
			// Single-screen locked layout
			sz << w;
			for (int i = 1; i < n; ++i)
				sz << 0;
		} else if (n >= 3) {
			// Dual-screen locked layout (Preview / Transition / Program)
			sz << (w * 44) / 100 << (w * 12) / 100 << (w * 44) / 100;
			for (int i = 3; i < n; ++i)
				sz << 0;
		} else {
			sz << (w * 50) / 100 << (w * 50) / 100;
		}
		m_sp->setSizes(sz);
		if (auto *lay = m_sp->layout())
			lay->invalidate();
	}

protected:
	bool eventFilter(QObject *obj, QEvent *ev) override {
		if (obj == m_sp && (ev->type() == QEvent::Resize || ev->type() == QEvent::Show || ev->type() == QEvent::LayoutRequest)) {
			QTimer::singleShot(0, this, [this]() { applyNow(); });
		}
		return QObject::eventFilter(obj, ev);
	}

private:
	QSplitter *m_sp;
	QWidget *m_root;
	bool m_studio;
};

static void vstudioToggleStudioSidePanels(QWidget *root, bool studioActive)
{
	const bool isHi = QLocale::system().name().startsWith(QStringLiteral("hi"), Qt::CaseInsensitive);
	for (auto *w : root->findChildren<QWidget *>()) {
		if (!w)
			continue;
		const QString name = w->objectName();
		const bool isTransPanel =
			name.contains(QStringLiteral("Transition"), Qt::CaseInsensitive) ||
			name.contains(QStringLiteral("TBar"), Qt::CaseInsensitive);
		const bool isFilterOrEffect =
			name.contains(QStringLiteral("Filter"), Qt::CaseInsensitive) ||
			name.contains(QStringLiteral("Effect"), Qt::CaseInsensitive);

		if (isTransPanel && !isFilterOrEffect && w != root) {
			w->setVisible(studioActive);
			if (!studioActive)
				w->setMaximumWidth(0);
			else
				w->setMaximumWidth(QWIDGETSIZE_MAX);
		}
		if (isFilterOrEffect && !studioActive) {
			if (auto *lbl = qobject_cast<QLabel *>(w)) {
				if (isHi && lbl->text().trimmed().isEmpty())
					lbl->setText(QStringLiteral("इफ़ेक्ट"));
			}
			w->setVisible(true);
		}
	}
}
} // namespace

static void vstudioApplyDualStudioLayoutV17(QWidget *root, QWidget *prog)
{
	if (!root)
		return;

	const bool isHi = QLocale::system().name().startsWith(QStringLiteral("hi"), Qt::CaseInsensitive);
	const QString progTitle = isHi ? QStringLiteral("प्रोग्राम") : QStringLiteral("Program");

	QLabel *keptProg = nullptr;
	for (auto *l : root->findChildren<QLabel *>()) {
		if (!l)
			continue;
		const QString o = l->objectName();
		const QString t = l->text().trimmed();
		const bool isProg = (t == QStringLiteral("Program") ||
				     t == QStringLiteral("प्रोग्राम") ||
				     t.contains(QStringLiteral("कार्यक्रम"), Qt::CaseInsensitive) ||
				     t == QStringLiteral("StudioMode.ProgramSceneLabel") ||
				     o.contains(QStringLiteral("ProgramSceneLabel"), Qt::CaseInsensitive) ||
				     t.startsWith(QStringLiteral("StudioMo"), Qt::CaseInsensitive));
		if (!isProg)
			continue;
		if (!keptProg) {
			keptProg = l;
			l->setText(progTitle);
			l->setWordWrap(false);
			l->setMaximumHeight(24);
			l->setVisible(true);
		} else {
			l->clear();
			l->setFixedHeight(0);
			l->setMaximumHeight(0);
			l->hide();
			if (auto *lay = l->parentWidget() ? l->parentWidget()->layout() : nullptr)
				lay->removeWidget(l);
		}
	}

	QSplitter *target = nullptr;
	for (QWidget *cur = prog ? prog->parentWidget() : root; cur; cur = cur->parentWidget()) {
		if (auto *sp = qobject_cast<QSplitter *>(cur); sp && sp->orientation() == Qt::Horizontal && sp->count() >= 2) {
			target = sp;
			break;
		}
	}
	if (!target) {
		for (auto *sp : root->findChildren<QSplitter *>()) {
			if (sp && sp->orientation() == Qt::Horizontal && sp->count() >= 2) {
				target = sp;
				break;
			}
		}
	}
	if (!target)
		return;

	const bool studioActive = (prog && prog->isVisible()) || (target->count() >= 3 && target->widget(2) && target->widget(2)->isVisible());
	vstudioToggleStudioSidePanels(root, studioActive);

	if (auto *oldObj = target->property("vstudio_lock_filter").value<QObject *>()) {
		oldObj->deleteLater();
	}
	auto *flt = new VStudioLockFilter(target, root, studioActive, target);
	flt->setObjectName(QStringLiteral("vstudio_lock_filter"));
	target->setProperty("vstudio_lock_filter", QVariant::fromValue<QObject *>(flt));
	target->installEventFilter(flt);

	flt->applyNow();
	for (int ms : {0, 80, 250, 600}) {
		QTimer::singleShot(ms, flt, [flt]() { flt->applyNow(); });
	}
}

void OBSBasic::ApplyPreviewProgramMode(bool enabled)
{
	vstudioApplyDualStudioLayoutV17(this, nullptr);
#ifdef VSTUDIO_UI_ONLY
	// UI-only mode: keep Preview/Program labels & layout without secondary native display crash
	if (enabled) {
		if (!programWidget) {
			programWidget = new QWidget(this);
			programLabel = new QLabel(QTStr("StudioMode.ProgramSceneLabel"), this);
			programLabel->setProperty("class", "label-preview-title");
			auto *programLayout = new QVBoxLayout();
			programLayout->setContentsMargins(6, 6, 6, 6);
			programLayout->addWidget(programLabel);
			programWidget->setLayout(programLayout);
		}
		if (ui && ui->previewLayout && programWidget->parentWidget() != ui->previewLayout->parentWidget()) {
			/* VSTUDIO_EQUAL_PREVIEW_PROGRAM_V4 */
		ui->previewLayout->addWidget(programWidget, 1);
		}
		vstudioApplyCanvasAspect(programWidget, false);
		programWidget->setVisible(true);
	} else if (programWidget) {
		programWidget->setVisible(false);
	}
#endif

	os_atomic_set_bool(&previewProgramMode, enabled);

	if (IsPreviewProgramMode()) {
		if (!previewEnabled) {
			EnablePreviewDisplay(true);
		}

		programWidget = new QWidget(this);
		CreateProgramDisplay();
		CreateProgramOptions();

		OBSScene curScene = GetCurrentScene();

		OBSSceneAutoRelease dup;
		if (sceneDuplicationMode) {
			dup = obs_scene_duplicate(curScene, obs_source_get_name(obs_scene_get_source(curScene)),
						  editPropertiesMode ? OBS_SCENE_DUP_PRIVATE_COPY
								     : OBS_SCENE_DUP_PRIVATE_REFS);
		} else {
			dup = std::move(OBSScene(curScene));
		}

		OBSSourceAutoRelease transition = obs_get_output_source(0);
		obs_source_t *dup_source = obs_scene_get_source(dup);
		obs_transition_set(transition, dup_source);

		if (curScene) {
			obs_source_t *source = obs_scene_get_source(curScene);
			obs_source_inc_showing(source);
			lastScene = OBSGetWeakRef(source);
			programScene = OBSGetWeakRef(source);
		}

		RefreshQuickTransitions();

		programLabel = new QLabel(QTStr("StudioMode.ProgramSceneLabel"), this);
		programLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
		programLabel->setProperty("class", "label-preview-title");

		programLayout = new QVBoxLayout();
		programLayout->setContentsMargins(0, 0, 0, 0);
		programLayout->setSpacing(0);

		programLayout->addWidget(programLabel);
		programLayout->addWidget(program);

		programWidget->setLayout(programLayout);

		ui->previewLayout->addWidget(programOptions);
		ui->previewLayout->addWidget(programWidget);
		ui->previewLayout->setAlignment(programOptions, Qt::AlignCenter);

		sizeObserver = new PreviewProgramSizeObserver(ui->preview, program, this);

		blog(LOG_INFO, "Switched to Preview/Program mode");
		blog(LOG_INFO, "-----------------------------"
			       "-------------------");
	} else {
		if (sizeObserver) {
			sizeObserver->stop();
			sizeObserver->deleteLater();
			sizeObserver.clear();
		}
		if (program) {
			program->disconnect(this);
			program->DestroyDisplay();
		}
		if (tBar)
			tBar->disconnect(this);

		OBSSource actualProgramScene = OBSGetStrongRef(programScene);
		if (!actualProgramScene) {
			actualProgramScene = GetCurrentSceneSource();
		} else {
			SetCurrentScene(actualProgramScene, true);
		}
		TransitionToScene(actualProgramScene, true);

		QWidget *optionsWidget = programOptions;
#ifdef __ANDROID__
		if (androidStudioOptionsScroll)
			optionsWidget = androidStudioOptionsScroll;
		androidStudioOptionsScroll.clear();
#endif
		QWidget *oldProgramWidget = programWidget;
		programOptions.clear();
		programWidget.clear();
		programLayout.clear();
		programLabel.clear();
		program.clear();
		transitionButton.clear();
		tBar = nullptr;
		tBarPosition.store(0, std::memory_order_relaxed);

		// A nested click can arrive while Qt is still showing these widgets.
		for (QWidget *widget : {optionsWidget, oldProgramWidget}) {
			if (widget) {
				ui->previewLayout->removeWidget(widget);
				widget->hide();
				widget->deleteLater();
			}
		}

		if (lastScene) {
			OBSSource actualLastScene = OBSGetStrongRef(lastScene);
			if (actualLastScene) {
				obs_source_dec_showing(actualLastScene);
			}
			lastScene = nullptr;
		}

		programScene = nullptr;
		swapScene = nullptr;
		prevFTBSource = nullptr;

		for (QuickTransition &qt : quickTransitions) {
			qt.button = nullptr;
		}

		if (!previewEnabled) {
			EnablePreviewDisplay(false);
		}

		ui->transitions->setEnabled(true);
		tBarActive = false;

		blog(LOG_INFO, "Switched to regular Preview mode");
		blog(LOG_INFO, "-----------------------------"
			       "-------------------");
	}

	ResetUI();
	UpdateTitleBar();
	emit PreviewProgramModeChanged(enabled);
	OnEvent(enabled ? OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED : OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED);
	vstudioApplyDualStudioLayoutV17(this, programWidget);
	QTimer::singleShot(150, this, [this]() { vstudioApplyDualStudioLayoutV17(this, programWidget); });
}

void OBSBasic::RenderProgram(void *data, uint32_t, uint32_t)
{
	GS_DEBUG_MARKER_BEGIN(GS_DEBUG_COLOR_DEFAULT, "RenderProgram");

	OBSBasic *window = static_cast<OBSBasic *>(data);
	obs_video_info ovi;

	obs_get_video_info(&ovi);

	window->programCX = int(window->programScale * float(ovi.base_width));
	window->programCY = int(window->programScale * float(ovi.base_height));

	gs_viewport_push();
	gs_projection_push();

	/* --------------------------------------- */

	gs_ortho(0.0f, float(ovi.base_width), 0.0f, float(ovi.base_height), -100.0f, 100.0f);
	gs_set_viewport(window->programX, window->programY, window->programCX, window->programCY);

	obs_render_main_texture_src_color_only();
	gs_load_vertexbuffer(nullptr);

	/* --------------------------------------- */

	gs_projection_pop();
	gs_viewport_pop();

	GS_DEBUG_MARKER_END();
}

void OBSBasic::ResizeProgram(uint32_t cx, uint32_t cy)
{
	if (!program || !IsPreviewProgramMode())
		return;

	/* resize program panel to fix to the top section of the window */
	const QSize targetSize = GetPixelSize(program);
	GetScaleAndCenterPos(int(cx), int(cy), targetSize.width() - PREVIEW_EDGE_SIZE * 2,
			     targetSize.height() - PREVIEW_EDGE_SIZE * 2, programX, programY, programScale);

	programX += float(PREVIEW_EDGE_SIZE);
	programY += float(PREVIEW_EDGE_SIZE);
}

void OBSBasic::UpdatePreviewProgramIndicators()
{
	bool labels = previewProgramMode ? config_get_bool(App()->GetUserConfig(), "BasicWindow", "StudioModeLabels")
					 : false;

	ui->previewLabel->setVisible(labels);

	if (programLabel) {
		programLabel->setVisible(labels);
	}

	if (!labels) {
		return;
	}

	QString preview =
		QTStr("StudioMode.PreviewSceneName").arg(QT_UTF8(obs_source_get_name(GetCurrentSceneSource())));

	QString program = QTStr("StudioMode.ProgramSceneName").arg(QT_UTF8(obs_source_get_name(GetProgramSource())));

	if (ui->previewLabel->text() != preview) {
		ui->previewLabel->setText(preview);
	}

	if (programLabel && programLabel->text() != program) {
		programLabel->setText(program);
	}
}

OBSSource OBSBasic::GetProgramSource()
{
	return OBSGetStrongRef(programScene);
}

void OBSBasic::ProgramViewContextMenuRequested(const QPoint &pos)
{
	QMenu popup(this);
	QPointer<QMenu> studioProgramProjector;

	studioProgramProjector = new QMenu(QTStr("Projector.Open.Program"));
	AddProjectorMenuMonitors(studioProgramProjector, this, &OBSBasic::OpenStudioProgramProjector);
	studioProgramProjector->addSeparator();
	studioProgramProjector->addAction(QTStr("Projector.Window"), this, &OBSBasic::OpenStudioProgramWindow);

	popup.addMenu(studioProgramProjector);

	popup.addSeparator();
	popup.addAction(QTStr("Screenshot.StudioProgram"), this, &OBSBasic::ScreenshotProgram);

	popup.exec(OBSMenuPos(program ? program->mapToGlobal(pos) : QPoint(-1, -1)));
}

void OBSBasic::EnablePreviewProgram()
{
	SetPreviewProgramMode(true);
}

void OBSBasic::DisablePreviewProgram()
{
	SetPreviewProgramMode(false);
}

void OBSBasic::OpenStudioProgramProjector()
{
	int monitor = sender()->property("monitor").toInt();
#ifdef __ANDROID__
	OpenProjector(nullptr, monitor, ProjectorType::StudioProgram, ExtractAndroidProjectorDisplayId(sender()));
#else
	OpenProjector(nullptr, monitor, ProjectorType::StudioProgram);
#endif
}

void OBSBasic::OpenStudioProgramWindow()
{
	OpenProjector(nullptr, -1, ProjectorType::StudioProgram);
}

