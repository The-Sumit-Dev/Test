// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/settings/settings_ai.h"

#include "api/api_compose_with_ai.h"
#include "ayu/ayu_settings.h"
#include "ayu/features/ai/ollama_ai.h"
#include "ayu/ui/settings/ayu_builder.h"
#include "ayu/ui/settings/settings_main.h"
#include "lang_auto.h"
#include "settings/sections/settings_shortcuts.h"
#include "settings/settings_builder.h"
#include "settings/settings_common.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/toast/toast.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QPointer>

namespace Settings {

using namespace Builder;
using namespace AyuBuilder;

namespace {

[[nodiscard]] QString ActiveModelLabel() {
	const auto &settings = AyuSettings::getInstance();
	const auto provider = settings.aiProvider();
	const auto model = settings.aiModel(provider).trimmed();
	return model.isEmpty()
		? Ayu::Ai::ProviderDefaultModel(provider)
		: model;
}

void ShowCustomModelBox(
		not_null<Window::SessionController*> controller,
		AiProvider provider,
		const QString &currentModel) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(
			u"%1 Model"_q.arg(Ayu::Ai::ProviderName(provider))));
		const auto container = box->verticalLayout();
		const auto placeholder = Ayu::Ai::ProviderDefaultModel(provider);
		const auto field = container->add(
			object_ptr<Ui::InputField>(
				container,
				st::defaultInputField,
				Ui::InputField::Mode::SingleLine,
				rpl::single(placeholder.isEmpty()
					? u"Enter model ID"_q
					: u"e.g. %1"_q.arg(placeholder)),
				currentModel),
			st::boxRowPadding);
		const auto save = [=] {
			const auto model = field->getLastText().trimmed();
			if (model.isEmpty()) {
				field->showError();
				return;
			}
			AyuSettings::getInstance().setAiModel(provider, model);
			box->closeBox();
		};
		field->submits() | rpl::on_next(save, field->lifetime());
		box->addButton(tr::lng_settings_save(), save);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		box->setFocusCallback([=] {
			field->setFocusFast();
		});
	}));
}

void BuildProviderSection(SectionBuilder &builder) {
	builder.addSubsectionTitle(rpl::single(u"AI Provider"_q));

	auto *settings = &AyuSettings::getInstance();
	const auto controller = builder.controller();

	const auto &providers = Ayu::Ai::AllProviders();
	auto providerLabels = std::vector<QString>();
	providerLabels.reserve(providers.size());
	for (const auto p : providers) {
		providerLabels.push_back(Ayu::Ai::ProviderName(p));
	}

	builder.addButton({
		.id = u"ayu/aiProvider"_q,
		.title = rpl::single(u"AI Type"_q),
		.icon = { &st::menuIconBot },
		.label = settings->aiProviderValue() | rpl::map(Ayu::Ai::ProviderName),
		.onClick = [=] {
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				const auto &all = Ayu::Ai::AllProviders();
				const auto current = AyuSettings::getInstance().aiProvider();
				auto currentIndex = 0;
				for (int i = 0; i < int(all.size()); ++i) {
					if (all[i] == current) {
						currentIndex = i;
						break;
					}
				}
				SingleChoiceBox(box, {
					.title = rpl::single(u"AI Type"_q),
					.options = providerLabels,
					.initialSelection = currentIndex,
					.callback = [=](int index) {
						const auto selected = (index >= 0 && index < int(all.size()))
							? all[index]
							: AiProvider::OllamaCloud;
						AyuSettings::getInstance().setAiProvider(selected);
					},
				});
			}));
		},
	});

	auto modelLabel = rpl::single(rpl::empty)
		| rpl::then(settings->aiConfigChanges())
		| rpl::map([] { return ActiveModelLabel(); });

	builder.addButton({
		.id = u"ayu/aiModel"_q,
		.title = rpl::single(u"Model"_q),
		.icon = { &st::menuIconInfo },
		.label = std::move(modelLabel),
		.onClick = [=] {
			const auto provider = AyuSettings::getInstance().aiProvider();
			auto models = Ayu::Ai::ProviderRecommendedModels(provider);
			const auto current = ActiveModelLabel();
			auto initialSelection = -1;
			for (int i = 0; i < int(models.size()); ++i) {
				if (models[i] == current) {
					initialSelection = i;
					break;
				}
			}
			if (initialSelection < 0 && !current.isEmpty()) {
				models.insert(models.begin(), current);
				initialSelection = 0;
			}
			auto labels = models;
			labels.push_back(u"Custom model..."_q);
			const auto customIndex = int(labels.size()) - 1;
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				SingleChoiceBox(box, {
					.title = rpl::single(
						u"%1 Model"_q.arg(Ayu::Ai::ProviderName(provider))),
					.options = labels,
					.initialSelection = std::max(0, initialSelection),
					.callback = [=](int index) {
						if (index == customIndex) {
							ShowCustomModelBox(controller, provider, current);
						} else if (index >= 0 && index < int(models.size())) {
							AyuSettings::getInstance().setAiModel(
								provider,
								models[index]);
						}
					},
				});
			}));
		},
		.shown = settings->aiProviderValue() | rpl::map([](AiProvider p) {
			return p != AiProvider::None;
		}),
	});
}

void BuildCredentialsSection(SectionBuilder &builder) {
	builder.scope([&] {
		builder.addSubsectionTitle(rpl::single(u"Provider Credentials"_q));

		builder.add([=](const WidgetContext &ctx) -> SectionBuilder::WidgetToAdd {
			auto container = object_ptr<Ui::VerticalLayout>(ctx.container);
			const auto layout = container.data();

			struct State {
				bool checking = false;
				rpl::variable<QString> status;
				rpl::variable<QString> keyPlaceholder;
			};
			const auto state = std::make_shared<State>();

			const auto defaultStatusFor = [](AiProvider p) {
				const auto &s = AyuSettings::getInstance();
				const auto name = Ayu::Ai::ProviderName(p);
				if (p == AiProvider::CustomOpenAI) {
					return s.aiCustomEndpoint().trimmed().isEmpty()
						? u"Enter your OpenAI-compatible Endpoint URL and click Check & Save."_q
						: u"Custom endpoint saved. Click Check & Save to test and save changes."_q;
				}
				return s.aiApiKey(p).trimmed().isEmpty()
					? u"Enter your %1 API key and click Check & Save. Telegram AI limits are bypassed."_q.arg(name)
					: u"Saved %1 API key found. Click Check & Save to verify or update."_q.arg(name);
			};

			const auto endpointWrap = layout->add(
				object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
					layout,
					object_ptr<Ui::VerticalLayout>(layout)));
			const auto endpointLayout = endpointWrap->entity();
			const auto endpointInput = endpointLayout->add(
				object_ptr<Ui::InputField>(
					endpointLayout,
					st::defaultInputField,
					Ui::InputField::Mode::SingleLine,
					rpl::single(u"Endpoint URL (e.g. http://localhost:11434/v1/chat/completions)"_q),
					AyuSettings::getInstance().aiCustomEndpoint()),
				st::settingsCheckboxPadding);

			const auto keyInput = layout->add(
				object_ptr<Ui::InputField>(
					layout,
					st::defaultInputField,
					Ui::InputField::Mode::SingleLine,
					state->keyPlaceholder.value(),
					AyuSettings::getInstance().activeAiApiKey()),
				st::settingsCheckboxPadding);

			const auto verifyButton = layout->add(
				object_ptr<Ui::RoundButton>(
					layout,
					rpl::single(u"Check & Save"_q),
					st::defaultActiveButton),
				st::settingsCheckboxPadding
					+ QMargins(0, st::settingsCheckboxesSkip, 0, 0));

			layout->add(
				object_ptr<Ui::FlatLabel>(
					layout,
					state->status.value(),
					st::boxDividerLabel),
				st::settingsCheckboxPadding
					+ QMargins(0, st::settingsCheckboxesSkip, 0, 0));

			const auto weakLayout = QPointer<Ui::VerticalLayout>(layout);
			const auto weakEndpointWrap = QPointer<Ui::SlideWrap<Ui::VerticalLayout>>(endpointWrap);
			const auto weakEndpoint = QPointer<Ui::InputField>(endpointInput);
			const auto weakInput = QPointer<Ui::InputField>(keyInput);
			const auto weakButton = QPointer<Ui::RoundButton>(verifyButton);
			const auto controller = ctx.controller;

			const auto syncUiToProvider = [=](AiProvider provider, bool instant) {
				state->keyPlaceholder = Ayu::Ai::ProviderApiKeyPlaceholder(provider);
				state->status = defaultStatusFor(provider);
				if (weakEndpointWrap) {
					weakEndpointWrap->toggle(
						Ayu::Ai::ProviderUsesCustomEndpoint(provider),
						instant ? anim::type::instant : anim::type::normal);
				}
				if (weakInput) {
					const auto savedKey = AyuSettings::getInstance().aiApiKey(provider);
					if (weakInput->getLastText() != savedKey) {
						weakInput->setText(savedKey);
					}
					weakInput->hideError();
				}
			};

			syncUiToProvider(AyuSettings::getInstance().aiProvider(), true);
			AyuSettings::getInstance().aiProviderChanges(
			) | rpl::on_next([=](AiProvider provider) {
				state->checking = false;
				if (weakButton) {
					weakButton->setText(rpl::single(u"Check & Save"_q));
				}
				syncUiToProvider(provider, false);
			}, layout->lifetime());

			const auto runCheckAndSave = [=] {
				if (state->checking || !weakInput) {
					return;
				}
				const auto &settings = AyuSettings::getInstance();
				const auto provider = settings.aiProvider();
				if (provider == AiProvider::None) {
					return;
				}
				const auto key = weakInput->getLastText().trimmed();
				const auto customEndpoint = weakEndpoint
					? weakEndpoint->getLastText().trimmed()
					: QString();

				if (Ayu::Ai::ProviderUsesCustomEndpoint(provider)
					&& customEndpoint.isEmpty()) {
					if (weakEndpoint) {
						weakEndpoint->showError();
					}
					state->status = u"Please enter an OpenAI-compatible Endpoint URL."_q;
					return;
				}
				if (Ayu::Ai::ProviderRequiresApiKey(provider) && key.isEmpty()) {
					weakInput->showError();
					state->status = u"Please enter your %1 API key first."_q
						.arg(Ayu::Ai::ProviderName(provider));
					return;
				}

				const auto model = ActiveModelLabel();
				const auto providerName = Ayu::Ai::ProviderName(provider);
				state->checking = true;
				if (weakButton) {
					weakButton->setText(rpl::single(u"Checking..."_q));
				}
				state->status = u"Checking %1 (%2)..."_q.arg(providerName, model);

				Ayu::Ai::Client::instance().checkConfiguration(
					provider,
					key,
					model,
					customEndpoint,
					[=] {
						if (!weakLayout) {
							return;
						}
						state->checking = false;
						if (weakButton) {
							weakButton->setText(rpl::single(u"Check & Save"_q));
						}
						auto &s = AyuSettings::getInstance();
						s.setAiProvider(provider);
						s.setAiModel(provider, model);
						s.setAiApiKey(provider, key);
						if (Ayu::Ai::ProviderUsesCustomEndpoint(provider)) {
							s.setAiCustomEndpoint(customEndpoint);
						}
						state->status = u"Verified and saved for %1 (%2)."_q
							.arg(providerName, model);
						controller->showToast(
							u"%1 verified and saved."_q.arg(providerName));
					},
					[=](const QString &error) {
						if (!weakLayout) {
							return;
						}
						state->checking = false;
						if (weakButton) {
							weakButton->setText(rpl::single(u"Check & Save"_q));
						}
						if (weakInput) {
							weakInput->showErrorNoFocus();
						}
						state->status = error;
						controller->showToast(error);
					});
			};

			verifyButton->setClickedCallback(runCheckAndSave);
			keyInput->submits() | rpl::on_next(
				runCheckAndSave,
				keyInput->lifetime());
			endpointInput->submits() | rpl::on_next(
				runCheckAndSave,
				endpointInput->lifetime());

			return {
				.widget = std::move(container),
			};
		});
	}, AyuSettings::getInstance().aiProviderValue() | rpl::map([](AiProvider p) {
		return p != AiProvider::None;
	}));
}

void BuildShortcutSection(SectionBuilder &builder) {
	builder.addSkip();
	builder.addDivider();
	builder.addSkip();
	builder.addSubsectionTitle(rpl::single(u"One-Click Message Polish"_q));

	builder.addSectionButton({
		.title = rpl::single(u"Polish Message Shortcut"_q),
		.targetSection = ShortcutsId(),
		.icon = { &st::menuIconShortcut },
	});

	const auto shortcut = Api::AiApplyShortcutText();
	const auto shortcutLabel = shortcut.isEmpty()
		? u"Ctrl+Shift+A"_q
		: shortcut;
	builder.addDividerText(rpl::single(
		u"Write any message (even a single line) and press the Polish shortcut ("_q
		+ shortcutLabel
		+ u") to rewrite it cleanly into a friendly, professional message. All AI features use your chosen provider instead of Telegram."_q));
}

const auto kMeta = BuildHelper({
	.id = AyuAi::Id(),
	.parentId = AyuMain::Id(),
	.title = u"AI Settings"_q,
	.icon = &st::menuIconBot,
}, [](SectionBuilder &builder) {
	builder.addSkip();
	BuildProviderSection(builder);
	builder.addSkip();
	BuildCredentialsSection(builder);
	BuildShortcutSection(builder);
	builder.addSkip();
});

} // namespace

rpl::producer<QString> AyuAi::title() {
	return rpl::single(u"AI Settings"_q);
}

AyuAi::AyuAi(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

void AyuAi::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kMeta.build);
	Ui::ResizeFitChild(this, content);
}

Type AyuAiId() {
	return AyuAi::Id();
}

} // namespace Settings
