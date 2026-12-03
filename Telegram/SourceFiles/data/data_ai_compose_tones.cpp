/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "data/data_ai_compose_tones.h"

#include "apiwrap.h"
#include "api/api_text_entities.h"
#include "data/data_session.h"
#include "main/main_session.h"

namespace Data {
namespace {

constexpr auto kRefreshInterval = 3600 * crl::time(1000);

} // namespace

AiComposeTones::AiComposeTones(not_null<Main::Session*> session)
: _session(session)
, _refreshTimer([=] { refresh(); }) {
	refresh();
	_refreshTimer.callEach(kRefreshInterval);
}

void AiComposeTones::refresh() {
	refreshWithHash(_hash);
}

void AiComposeTones::refreshWithHash(uint64 hash) {
	if (_list.empty()) {
		_list = {
			AiComposeTone{
				.slug = u"friendly"_q,
				.title = u"Friendly"_q,
				.prompt = u"warm, friendly, approachable, and conversational"_q,
				.isDefault = true,
				.defaultType = u"friendly"_q,
			},
			AiComposeTone{
				.slug = u"professional"_q,
				.title = u"Professional"_q,
				.prompt = u"clear, polite, professional, and well-structured"_q,
				.isDefault = true,
				.defaultType = u"professional"_q,
			},
			AiComposeTone{
				.slug = u"casual"_q,
				.title = u"Casual"_q,
				.prompt = u"relaxed, natural, and casual"_q,
				.isDefault = true,
				.defaultType = u"casual"_q,
			},
			AiComposeTone{
				.slug = u"concise"_q,
				.title = u"Concise"_q,
				.prompt = u"brief, direct, and concise while keeping full meaning"_q,
				.isDefault = true,
				.defaultType = u"concise"_q,
			},
			AiComposeTone{
				.slug = u"formal"_q,
				.title = u"Formal"_q,
				.prompt = u"formal, respectful, and polished"_q,
				.isDefault = true,
				.defaultType = u"formal"_q,
			},
			AiComposeTone{
				.slug = u"witty"_q,
				.title = u"Witty"_q,
				.prompt = u"lighthearted, clever, and engaging"_q,
				.isDefault = true,
				.defaultType = u"witty"_q,
			},
		};
		_updates.fire({});
	}

	if (_refreshRequestId) {
		if (hash == 0) {
			_pendingRefresh = PendingRefresh::Full;
		} else if (_pendingRefresh == PendingRefresh::None) {
			_pendingRefresh = PendingRefresh::Incremental;
		}
		return;
	}
	_refreshRequestId = _session->api().request(MTPaicompose_GetTones(
		MTP_long(hash)
	)).done([=](const MTPaicompose_Tones &result) {
		_refreshRequestId = 0;
		result.match([&](const MTPDaicompose_tones &data) {
			_session->data().processUsers(data.vusers());
			_hash = data.vhash().v;
			for (const auto &raw : data.vtones().v) {
				const auto parsed = parseTone(raw);
				if (!parsed.emojiId) {
					continue;
				}
				const auto key = parsed.isDefault
					? parsed.defaultType
					: parsed.slug;
				for (auto &local : _list) {
					const auto localKey = local.isDefault
						? local.defaultType
						: local.slug;
					if (localKey.compare(key, Qt::CaseInsensitive) == 0
						|| local.title.compare(
							parsed.title,
							Qt::CaseInsensitive) == 0) {
						local.emojiId = parsed.emojiId;
						break;
					}
				}
			}
			_updates.fire({});
		}, [](const MTPDaicompose_tonesNotModified &) {
		});
		finishRefresh();
	}).fail([=] {
		_refreshRequestId = 0;
		finishRefresh();
	}).send();
}

void AiComposeTones::parseTones(const QVector<MTPAiComposeTone> &list) {
	_list.clear();
	_list.reserve(list.size());
	for (const auto &tone : list) {
		_list.push_back(parseTone(tone));
	}
	reapplyRecentCustomToneOrder();
}

AiComposeTone AiComposeTones::parseTone(
		const MTPAiComposeTone &tone) const {
	return tone.match([&](const MTPDaiComposeTone &data) {
		auto result = AiComposeTone{
			.id = data.vid().v,
			.accessHash = data.vaccess_hash().v,
			.slug = qs(data.vslug()),
			.title = qs(data.vtitle()),
			.emojiId = data.vemoji_id().value_or_empty(),
			.prompt = qs(data.vprompt().value_or_empty()),
			.installsCount = data.vinstalls_count().value_or_empty(),
			.authorId = data.vauthor_id()
				? UserId(data.vauthor_id()->v)
				: UserId(0),
			.creator = data.is_creator(),
		};
		if (const auto example = data.vexample_english()) {
			example->match([&](const MTPDaiComposeToneExample &d) {
				result.firstExample = AiComposeToneExample{
					.from = Api::ParseTextWithEntities(_session, d.vfrom()),
					.to = Api::ParseTextWithEntities(_session, d.vto()),
				};
			});
		}
		return result;
	}, [&](const MTPDaiComposeToneDefault &data) {
		return AiComposeTone{
			.title = qs(data.vtitle()),
			.emojiId = data.vemoji_id().v,
			.isDefault = true,
			.defaultType = qs(data.vtone()),
		};
	});
}

void AiComposeTones::create(
		const QString &title,
		const QString &prompt,
		DocumentId emojiId,
		bool displayAuthor,
		Fn<void(AiComposeTone)> done,
		Fn<void(const MTP::Error &)> fail) {
	Q_UNUSED(title);
	Q_UNUSED(prompt);
	Q_UNUSED(emojiId);
	Q_UNUSED(displayAuthor);
	Q_UNUSED(done);
	if (fail) {
		fail(MTP::Error::Local(
			"LOCAL_AI_ONLY",
			"Telegram AI styles are disabled; use local styles or a custom prompt."));
	}
}

void AiComposeTones::update(
		const AiComposeTone &tone,
		std::optional<QString> title,
		std::optional<QString> prompt,
		std::optional<DocumentId> emojiId,
		std::optional<bool> displayAuthor,
		Fn<void(AiComposeTone)> done,
		Fn<void(const MTP::Error &)> fail) {
	Q_UNUSED(tone);
	Q_UNUSED(title);
	Q_UNUSED(prompt);
	Q_UNUSED(emojiId);
	Q_UNUSED(displayAuthor);
	Q_UNUSED(done);
	if (fail) {
		fail(MTP::Error::Local(
			"LOCAL_AI_ONLY",
			"Telegram AI styles are disabled; use local styles or a custom prompt."));
	}
}

void AiComposeTones::save(
		const AiComposeTone &tone,
		bool unsave,
		Fn<void()> done,
		Fn<void(const MTP::Error &)> fail) {
	Q_UNUSED(tone);
	Q_UNUSED(unsave);
	Q_UNUSED(done);
	if (fail) {
		fail(MTP::Error::Local(
			"LOCAL_AI_ONLY",
			"Telegram AI styles are disabled."));
	}
}

void AiComposeTones::remove(
		const AiComposeTone &tone,
		Fn<void()> done) {
	if (!tone.isDefault) {
		removeCustomTone(tone.id);
		forgetRecentCustomTone(tone.id);
		_updates.fire({});
	}
	if (done) {
		done();
	}
}

void AiComposeTones::resolve(
		const QString &slug,
		Fn<void(AiComposeTone)> done,
		Fn<void(const MTP::Error &)> fail) {
	refresh();
	for (const auto &tone : _list) {
		if (tone.slug == slug || tone.defaultType == slug) {
			if (done) {
				done(tone);
			}
			return;
		}
	}
	if (fail) {
		fail(MTP::Error::Local("TONE_NOT_FOUND", "Style not found."));
	}
}

void AiComposeTones::getToneExample(
		const AiComposeTone &tone,
		int num,
		Fn<void(AiComposeToneExample)> done,
		Fn<void(const MTP::Error &)> fail) {
	Q_UNUSED(tone);
	Q_UNUSED(num);
	Q_UNUSED(done);
	if (fail) {
		fail(MTP::Error::Local("LOCAL_AI_ONLY", "Preview example unavailable."));
	}
}

void AiComposeTones::applyUpdate() {
	refresh();
}

void AiComposeTones::finishRefresh() {
	const auto pending = _pendingRefresh;
	_pendingRefresh = PendingRefresh::None;
	if (pending == PendingRefresh::None) {
		return;
	}
	refreshWithHash((pending == PendingRefresh::Full) ? 0 : _hash);
}

void AiComposeTones::promoteCustomTone(AiComposeTone tone) {
	if (tone.isDefault) {
		return;
	}
	removeCustomTone(tone.id);
	rememberRecentCustomTone(tone.id);
	_list.insert(begin(_list), std::move(tone));
}

void AiComposeTones::removeCustomTone(uint64 id) {
	const auto i = ranges::find(_list, id, &AiComposeTone::id);
	if (i != end(_list)) {
		_list.erase(i);
	}
}

void AiComposeTones::rememberRecentCustomTone(uint64 id) {
	const auto i = ranges::find(_recentCustomToneIds, id);
	if (i != end(_recentCustomToneIds)) {
		_recentCustomToneIds.erase(i);
	}
	_recentCustomToneIds.insert(begin(_recentCustomToneIds), id);
}

void AiComposeTones::forgetRecentCustomTone(uint64 id) {
	const auto i = ranges::find(_recentCustomToneIds, id);
	if (i != end(_recentCustomToneIds)) {
		_recentCustomToneIds.erase(i);
	}
}

void AiComposeTones::reapplyRecentCustomToneOrder() {
	auto reordered = std::vector<AiComposeTone>();
	reordered.reserve(_list.size());

	auto recent = std::vector<uint64>();
	recent.reserve(_recentCustomToneIds.size());
	for (const auto id : _recentCustomToneIds) {
		const auto i = ranges::find(_list, id, &AiComposeTone::id);
		if (i != end(_list) && !i->isDefault) {
			reordered.push_back(*i);
			recent.push_back(id);
		}
	}
	for (const auto &tone : _list) {
		const auto promoted = !tone.isDefault
			&& (ranges::find(recent, tone.id) != end(recent));
		if (!promoted) {
			reordered.push_back(tone);
		}
	}
	_recentCustomToneIds = std::move(recent);
	_list = std::move(reordered);
}

MTPInputAiComposeTone AiComposeTones::toneToMTP(
		const AiComposeTone &tone) const {
	return tone.isDefault
		? MTP_inputAiComposeToneDefault(MTP_string(tone.defaultType))
		: MTP_inputAiComposeToneID(
			MTP_long(tone.id),
			MTP_long(tone.accessHash));
}

const std::vector<AiComposeTone> &AiComposeTones::list() const {
	return _list;
}

rpl::producer<> AiComposeTones::updated() const {
	return _updates.events();
}

} // namespace Data
