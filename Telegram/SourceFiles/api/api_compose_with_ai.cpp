/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_compose_with_ai.h"

#include "api/api_text_entities.h"
#include "apiwrap.h"
#include "ayu/ayu_settings.h"
#include "ayu/features/ai/ai_client.h"
#include "base/options.h"
#include "core/shortcuts.h"
#include "data/data_ai_compose_tones.h"
#include "data/data_session.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/layers/show.h"
#include "ui/widgets/fields/input_field.h"

#include <QtCore/QStringList>

namespace Api {
namespace {

base::options::option<QString> OptionAiApplyToneSlug({
	.id = "ai-apply-tone-slug",
	.name = "AI apply tone slug",
	.description = "Slug of the AI compose tone bound to the in-place"
		" apply hotkey. Empty means no tone is bound.",
});

[[nodiscard]] MTPTextWithEntities Serialize(
		not_null<Main::Session*> session,
		const TextWithEntities &text) {
	return MTP_textWithEntities(
		MTP_string(text.text),
		EntitiesToMTP(session, text.entities, ConvertOption::SkipLocal));
}

[[nodiscard]] QString ResolveToneDescription(
		not_null<Main::Session*> session,
		const ComposeWithAi::ToneRef &tone) {
	if (!tone.customPrompt.trimmed().isEmpty()) {
		return tone.customPrompt.trimmed();
	}
	if (!tone.defaultTone.isEmpty()) {
		for (const auto &preset : session->data().aiComposeTones().list()) {
			if (preset.defaultType == tone.defaultTone
				|| preset.slug == tone.defaultTone) {
				if (!preset.prompt.isEmpty()) {
					return preset.prompt;
				}
				if (!preset.title.isEmpty()) {
					return preset.title;
				}
			}
		}
		return tone.defaultTone;
	}
	return QString();
}

[[nodiscard]] QString BuildSystemPrompt(
		not_null<Main::Session*> session,
		const ComposeWithAi::Request &req) {
	auto parts = QStringList{
		u"You are an expert writing assistant for chat messages."_q,
	};
	if (!req.translateToLang.trimmed().isEmpty()) {
		parts.push_back(
			u"Translate the message accurately and naturally into language code/name '%1'."_q
				.arg(req.translateToLang.trimmed()));
	}
	if (req.proofread) {
		parts.push_back(
			u"Fix all grammar, spelling, punctuation, and clarity issues while preserving the original meaning and intent."_q);
	}
	if (req.tone) {
		const auto desc = ResolveToneDescription(session, *req.tone);
		if (!desc.isEmpty()) {
			parts.push_back(
				u"Apply this style/instruction: %1."_q.arg(desc));
		}
	}
	if (req.emojify) {
		parts.push_back(
			u"Add a few relevant, natural emojis where appropriate."_q);
	}
	if (parts.size() == 1) {
		parts.push_back(Ayu::Ai::BuildPolishPrompt());
	}
	parts.push_back(
		u"Return ONLY the final rewritten message text with no surrounding quotes, no explanations, and no markdown code fences."_q);
	return parts.join(u" "_q);
}

} // namespace

ComposeWithAi::ComposeWithAi(not_null<ApiWrap*> api)
: _session(&api->session())
, _api(&api->instance()) {
}

ComposeWithAi::~ComposeWithAi() {
	*_alive = false;
	for (const auto &[id, ollamaId] : _ollamaRequests) {
		Q_UNUSED(id);
		Ayu::Ai::OllamaClient::instance().cancel(ollamaId);
	}
	_ollamaRequests.clear();
}

MTPInputAiComposeTone ComposeWithAi::SerializeTone(
		const std::optional<ToneRef> &tone) {
	if (!tone) {
		return MTPInputAiComposeTone();
	} else if (tone->id) {
		return MTP_inputAiComposeToneID(
			MTP_long(tone->id),
			MTP_long(tone->accessHash));
	} else if (!tone->customPrompt.isEmpty()) {
		return MTP_inputAiComposeToneSingleUse(
			MTP_string(tone->customPrompt));
	}
	return MTP_inputAiComposeToneDefault(MTP_string(tone->defaultTone));
}

mtpRequestId ComposeWithAi::request(
		Request request,
		Fn<void(Result &&)> done,
		Fn<void(const MTP::Error &)> fail) {
	const auto systemPrompt = BuildSystemPrompt(_session, request);
	const auto id = (_nextRequestId == 0) ? 1 : _nextRequestId++;
	if (_nextRequestId == 0) {
		_nextRequestId = 1;
	}
	const auto alive = _alive;

	const auto aiRequestId = Ayu::Ai::Client::instance().requestFromSettings(
		systemPrompt,
		request.text.text,
		[=, done = std::move(done)](const QString &reply) mutable {
			if (!*alive) {
				return;
			}
			_ollamaRequests.erase(id);
			if (done) {
				done(Result{
					.resultText = TextWithEntities{ .text = reply },
				});
			}
		},
		[=, fail = std::move(fail)](const QString &error) mutable {
			if (!*alive) {
				return;
			}
			_ollamaRequests.erase(id);
			if (fail) {
				fail(MTP::Error::Local(u"EXTERNAL_AI_ERROR"_q, error));
			}
		});
	if (!aiRequestId) {
		return 0;
	}
	_ollamaRequests.emplace(id, aiRequestId);
	return id;
}

void ComposeWithAi::cancel(mtpRequestId requestId) {
	if (!requestId) {
		return;
	}
	if (const auto aiId = _ollamaRequests.take(requestId)) {
		Ayu::Ai::Client::instance().cancel(*aiId);
	}
}

ComposeWithAi::Diff ComposeWithAi::ParseDiff(
		not_null<Main::Session*> session,
		const MTPTextWithEntities &text) {
	const auto &data = text.data();
	auto result = Diff{
		.text = ParseTextWithEntities(session, text),
	};
	const auto &entities = data.ventities().v;
	result.entities.reserve(entities.size());
	for (const auto &entity : entities) {
		entity.match([&](const MTPDmessageEntityDiffInsert &data) {
			result.entities.push_back({
				.type = DiffEntity::Type::Insert,
				.offset = data.voffset().v,
				.length = data.vlength().v,
			});
		}, [&](const MTPDmessageEntityDiffReplace &data) {
			result.entities.push_back({
				.type = DiffEntity::Type::Replace,
				.offset = data.voffset().v,
				.length = data.vlength().v,
				.oldText = qs(data.vold_text()),
			});
		}, [&](const MTPDmessageEntityDiffDelete &data) {
			result.entities.push_back({
				.type = DiffEntity::Type::Delete,
				.offset = data.voffset().v,
				.length = data.vlength().v,
			});
		}, [](const auto &) {
		});
	}
	return result;
}

void ApplyAiInPlaceBySlug(
		not_null<Main::Session*> session,
		TextWithEntities text,
		QString slug,
		Fn<void(TextWithEntities)> done,
		Fn<void(const MTP::Error &)> fail) {
	auto apply = [=, text = std::move(text), done = std::move(done)](
			ComposeWithAi::ToneRef tone) mutable {
		session->api().composeWithAi().request({
			.text = std::move(text),
			.tone = std::move(tone),
		}, [done = std::move(done)](ComposeWithAi::Result &&result) {
			if (done) {
				done(std::move(result.resultText));
			}
		}, fail);
	};
	auto &tones = session->data().aiComposeTones();
	for (const auto &cached : tones.list()) {
		if (!cached.isDefault && cached.slug == slug) {
			apply({ .id = cached.id, .accessHash = cached.accessHash });
			return;
		}
	}
	tones.resolve(slug, [apply = std::move(apply)](
			Data::AiComposeTone tone) mutable {
		if (tone.isDefault) {
			apply({ .defaultTone = tone.defaultType });
		} else {
			apply({ .id = tone.id, .accessHash = tone.accessHash });
		}
	}, std::move(fail));
}

QString AiApplyBoundSlug() {
	return OptionAiApplyToneSlug.value();
}

void SetAiApplyBoundSlug(const QString &slug) {
	OptionAiApplyToneSlug.set(slug);
}

void ClearAiApplyBoundSlug() {
	OptionAiApplyToneSlug.set(QString());
}

[[nodiscard]] QString AiShortcutText(Shortcuts::Command command) {
	for (const auto &[keys, commands] : Shortcuts::KeysCurrents()) {
		if (commands.contains(command)) {
			auto result = keys.toString();
#if defined Q_OS_MAC
			result = result.replace(u"Ctrl+"_q, QString() + QChar(0x2318));
			result = result.replace(u"Meta+"_q, QString() + QChar(0x2303));
			result = result.replace(u"Alt+"_q, QString() + QChar(0x2325));
			result = result.replace(u"Shift+"_q, QString() + QChar(0x21E7));
#endif // Q_OS_MAC
			return result;
		}
	}
	return QString();
}

void TriggerAiInPlace(
		not_null<Main::Session*> session,
		std::shared_ptr<Ui::Show> show,
		not_null<QObject*> guard,
		not_null<Ui::InputField*> field,
		TextWithEntities fullFieldText,
		Fn<void(TextWithTags textWithTags, int cursor)> applyToField,
		bool fixOnly) {
	const auto slug = fixOnly ? QString() : AiApplyBoundSlug();
	const auto cursor = field->textCursor();
	const auto hasSelection = cursor.hasSelection();
	const auto selectionStart = cursor.selectionStart();
	const auto selectionEnd = cursor.selectionEnd();
	const auto savedCursorPosition = cursor.position();
	auto text = TextWithEntities();
	if (hasSelection) {
		const auto part = field->getTextWithTagsPart(
			selectionStart,
			selectionEnd);
		text = {
			part.text,
			TextUtilities::ConvertTextTagsToEntities(part.tags),
		};
	} else {
		text = std::move(fullFieldText);
	}
	if (text.text.trimmed().isEmpty()) {
		show->showToast(tr::lng_ai_compose_apply_empty(tr::now));
		return;
	}
	if (AyuSettings::getInstance().hasAiConfigured()) {
		show->showToast(
			fixOnly ? u"Fixing message..."_q : u"Polishing message..."_q,
			1500);
	}
	const auto fieldRaw = field.get();
	auto onDone = crl::guard(guard.get(), [=](TextWithEntities result) {
		auto replacement = TextWithTags{
			result.text,
			TextUtilities::ConvertEntitiesToTextTags(result.entities),
		};
		auto full = TextWithTags();
		auto restoreCursor = 0;
		if (hasSelection) {
			const auto fullLength = int(
				fieldRaw->getTextWithTags().text.size());
			const auto from = std::clamp(
				selectionStart,
				0,
				fullLength);
			const auto till = std::clamp(
				selectionEnd,
				from,
				fullLength);
			auto before = fieldRaw->getTextWithTagsPart(0, from);
			auto after = fieldRaw->getTextWithTagsPart(till);
			const auto shiftMiddle = int(before.text.size());
			const auto shiftAfter = shiftMiddle
				+ int(replacement.text.size());
			full.text = before.text
				+ replacement.text
				+ after.text;
			full.tags = std::move(before.tags);
			full.tags.reserve(full.tags.size()
				+ replacement.tags.size()
				+ after.tags.size());
			for (const auto &tag : replacement.tags) {
				full.tags.push_back({
					tag.offset + shiftMiddle,
					tag.length,
					tag.id,
				});
			}
			for (const auto &tag : after.tags) {
				full.tags.push_back({
					tag.offset + shiftAfter,
					tag.length,
					tag.id,
				});
			}
			restoreCursor = shiftAfter;
		} else {
			full = std::move(replacement);
			restoreCursor = std::clamp(
				savedCursorPosition,
				0,
				int(full.text.size()));
		}
		applyToField(std::move(full), restoreCursor);
	});
	auto onFail = crl::guard(guard.get(), [=](const MTP::Error &error) {
		if (MTP::IgnoreError(error)) {
			return;
		}
		const auto type = error.type();
		const auto msg = error.description().isEmpty()
			? type
			: error.description();
		if (type == u"AICOMPOSE_TONE_SLUG_INVALID"_q
			|| type == u"AICOMPOSE_TONE_INVALID"_q
			|| type == u"TONE_NOT_FOUND"_q) {
			ClearAiApplyBoundSlug();
		}
		show->showToast(msg, 6000);
	});
	if (!slug.isEmpty()) {
		ApplyAiInPlaceBySlug(
			session,
			std::move(text),
			slug,
			std::move(onDone),
			std::move(onFail));
	} else {
		auto request = ComposeWithAi::Request{
			.text = std::move(text),
			.proofread = true,
		};
		if (!fixOnly) {
			request.tone = ComposeWithAi::ToneRef{
				.customPrompt = Ayu::Ai::BuildPolishPrompt(),
			};
		}
		session->api().composeWithAi().request(
			std::move(request),
			[onDone = std::move(onDone)](ComposeWithAi::Result &&result) mutable {
				onDone(std::move(result.resultText));
			},
			std::move(onFail));
	}
}

QString AiApplyShortcutText() {
	return AiShortcutText(Shortcuts::Command::ComposeAiApplyInPlace);
}

QString AiFixShortcutText() {
	return AiShortcutText(Shortcuts::Command::ComposeAiFixInPlace);
}

void TriggerAiApplyInPlace(
		not_null<Main::Session*> session,
		std::shared_ptr<Ui::Show> show,
		not_null<QObject*> guard,
		not_null<Ui::InputField*> field,
		TextWithEntities fullFieldText,
		Fn<void(TextWithTags textWithTags, int cursor)> applyToField) {
	TriggerAiInPlace(
		session,
		std::move(show),
		guard,
		field,
		std::move(fullFieldText),
		std::move(applyToField),
		false);
}

void TriggerAiFixInPlace(
		not_null<Main::Session*> session,
		std::shared_ptr<Ui::Show> show,
		not_null<QObject*> guard,
		not_null<Ui::InputField*> field,
		TextWithEntities fullFieldText,
		Fn<void(TextWithTags textWithTags, int cursor)> applyToField) {
	TriggerAiInPlace(
		session,
		std::move(show),
		guard,
		field,
		std::move(fullFieldText),
		std::move(applyToField),
		true);
}

} // namespace Api
