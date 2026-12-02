// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/ai/ollama_ai.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <array>
#include <memory>

namespace Ayu::Ai {
namespace {

constexpr auto kChatTimeoutMs = 35000;

enum class WireProtocol {
	None,
	OllamaChat,
	OpenAiChat,
	AnthropicMessages,
	GeminiGenerateContent,
};

constexpr auto kMaxRecommendedModels = 8;

struct ProviderMeta {
	AiProvider provider = AiProvider::None;
	WireProtocol protocol = WireProtocol::None;
	const char *name = "";
	const char *endpoint = "";
	const char *defaultModel = "";
	const char *keyPlaceholder = "";
	bool requiresApiKey = true;
	bool customEndpoint = false;
	std::array<const char*, kMaxRecommendedModels> recommendedModels = {};
};

constexpr auto kProviderTable = std::array{
	ProviderMeta{
		.provider = AiProvider::None,
		.protocol = WireProtocol::None,
		.name = "Disabled",
		.requiresApiKey = false,
	},
	ProviderMeta{
		.provider = AiProvider::OpenAI,
		.protocol = WireProtocol::OpenAiChat,
		.name = "OpenAI",
		.endpoint = "https://api.openai.com/v1/chat/completions",
		.defaultModel = "gpt-4o-mini",
		.keyPlaceholder = "OpenAI API Key (sk-...)",
		.recommendedModels = {
			"gpt-4o-mini",
			"gpt-4.1-mini",
			"gpt-4.1",
			"gpt-4o",
			"o4-mini",
		},
	},
	ProviderMeta{
		.provider = AiProvider::GoogleGemini,
		.protocol = WireProtocol::GeminiGenerateContent,
		.name = "Google Gemini",
		.endpoint = "https://generativelanguage.googleapis.com/v1beta/models",
		.defaultModel = "gemini-2.5-flash",
		.keyPlaceholder = "Google AI Studio API Key (AIza...)",
		.recommendedModels = {
			"gemini-2.5-flash",
			"gemini-2.5-flash-lite",
			"gemini-2.5-pro",
			"gemini-2.0-flash",
		},
	},
	ProviderMeta{
		.provider = AiProvider::Anthropic,
		.protocol = WireProtocol::AnthropicMessages,
		.name = "Claude (Anthropic)",
		.endpoint = "https://api.anthropic.com/v1/messages",
		.defaultModel = "claude-3-5-haiku-latest",
		.keyPlaceholder = "Anthropic API Key (sk-ant-...)",
		.recommendedModels = {
			"claude-3-5-haiku-latest",
			"claude-sonnet-4-20250514",
			"claude-3-7-sonnet-latest",
			"claude-opus-4-20250514",
		},
	},
	ProviderMeta{
		.provider = AiProvider::Groq,
		.protocol = WireProtocol::OpenAiChat,
		.name = "Groq",
		.endpoint = "https://api.groq.com/openai/v1/chat/completions",
		.defaultModel = "llama-3.3-70b-versatile",
		.keyPlaceholder = "Groq API Key (gsk_...)",
		.recommendedModels = {
			"llama-3.3-70b-versatile",
			"llama-3.1-8b-instant",
			"meta-llama/llama-4-scout-17b-16e-instruct",
			"qwen-qwq-32b",
			"gemma2-9b-it",
		},
	},
	ProviderMeta{
		.provider = AiProvider::OllamaCloud,
		.protocol = WireProtocol::OllamaChat,
		.name = "Ollama Cloud",
		.endpoint = "https://ollama.com/api/chat",
		.defaultModel = "gpt-oss:20b",
		.keyPlaceholder = "Ollama Cloud API Key",
		.recommendedModels = {
			"gpt-oss:20b",
			"gemma4:31b",
			"deepseek-v4.1-flash",
			"minimax-m3.1-flash",
			"glm-5.3-flash",
			"kimi-k2.6",
			"gpt-oss:120b",
		},
	},
	ProviderMeta{
		.provider = AiProvider::OpenRouter,
		.protocol = WireProtocol::OpenAiChat,
		.name = "OpenRouter",
		.endpoint = "https://openrouter.ai/api/v1/chat/completions",
		.defaultModel = "openai/gpt-4o-mini",
		.keyPlaceholder = "OpenRouter API Key (sk-or-...)",
		.recommendedModels = {
			"openai/gpt-4o-mini",
			"google/gemini-2.5-flash",
			"anthropic/claude-3.5-haiku",
			"meta-llama/llama-3.3-70b-instruct:free",
			"deepseek/deepseek-chat-v3-0324:free",
		},
	},
	ProviderMeta{
		.provider = AiProvider::DeepSeek,
		.protocol = WireProtocol::OpenAiChat,
		.name = "DeepSeek",
		.endpoint = "https://api.deepseek.com/chat/completions",
		.defaultModel = "deepseek-chat",
		.keyPlaceholder = "DeepSeek API Key (sk-...)",
		.recommendedModels = {
			"deepseek-chat",
			"deepseek-reasoner",
		},
	},
	ProviderMeta{
		.provider = AiProvider::Mistral,
		.protocol = WireProtocol::OpenAiChat,
		.name = "Mistral AI",
		.endpoint = "https://api.mistral.ai/v1/chat/completions",
		.defaultModel = "mistral-small-latest",
		.keyPlaceholder = "Mistral API Key",
		.recommendedModels = {
			"mistral-small-latest",
			"mistral-medium-latest",
			"mistral-large-latest",
			"open-mistral-nemo",
		},
	},
	ProviderMeta{
		.provider = AiProvider::XAI,
		.protocol = WireProtocol::OpenAiChat,
		.name = "xAI (Grok)",
		.endpoint = "https://api.x.ai/v1/chat/completions",
		.defaultModel = "grok-3-mini-fast",
		.keyPlaceholder = "xAI API Key (xai-...)",
		.recommendedModels = {
			"grok-3-mini-fast",
			"grok-3-mini",
			"grok-3-fast",
			"grok-3",
		},
	},
	ProviderMeta{
		.provider = AiProvider::Together,
		.protocol = WireProtocol::OpenAiChat,
		.name = "Together AI",
		.endpoint = "https://api.together.xyz/v1/chat/completions",
		.defaultModel = "meta-llama/Llama-3.3-70B-Instruct-Turbo",
		.keyPlaceholder = "Together AI API Key",
		.recommendedModels = {
			"meta-llama/Llama-3.3-70B-Instruct-Turbo",
			"meta-llama/Llama-3.3-70B-Instruct-Turbo-Free",
			"Qwen/Qwen2.5-72B-Instruct-Turbo",
			"deepseek-ai/DeepSeek-V3",
		},
	},
	ProviderMeta{
		.provider = AiProvider::CustomOpenAI,
		.protocol = WireProtocol::OpenAiChat,
		.name = "Custom (OpenAI-Compatible)",
		.endpoint = "http://localhost:11434/v1/chat/completions",
		.defaultModel = "gpt-4o-mini",
		.keyPlaceholder = "API Key (optional for local endpoints)",
		.requiresApiKey = false,
		.customEndpoint = true,
		.recommendedModels = {
			"gpt-4o-mini",
			"llama3.2",
			"qwen2.5",
		},
	},
};

[[nodiscard]] const ProviderMeta &MetaFor(AiProvider provider) {
	for (const auto &entry : kProviderTable) {
		if (entry.provider == provider) {
			return entry;
		}
	}
	return kProviderTable[0];
}

[[nodiscard]] QUrl ResolveEndpointUrl(
		const ProviderMeta &meta,
		const QString &model,
		const QString &customEndpoint) {
	if (meta.protocol == WireProtocol::GeminiGenerateContent) {
		const auto encodedModel = QString::fromUtf8(
			QUrl::toPercentEncoding(model));
		return QUrl(u"%1/%2:generateContent"_q.arg(
			QString::fromLatin1(meta.endpoint),
			encodedModel));
	}
	if (!meta.customEndpoint) {
		return QUrl(QString::fromLatin1(meta.endpoint));
	}
	const auto raw = customEndpoint.trimmed();
	if (raw.isEmpty()) {
		return QUrl();
	}
	auto url = QUrl::fromUserInput(raw);
	if (!url.isValid() || (url.scheme() != u"http"_q && url.scheme() != u"https"_q)) {
		return QUrl();
	}
	auto path = url.path();
	while (path.endsWith('/')) {
		path.chop(1);
	}
	if (path.isEmpty()) {
		url.setPath(u"/v1/chat/completions"_q);
	} else if (path.endsWith(u"/v1"_q, Qt::CaseInsensitive)
		|| path.endsWith(u"/openai/v1"_q, Qt::CaseInsensitive)) {
		url.setPath(path + u"/chat/completions"_q);
	}
	return url;
}

[[nodiscard]] QString ExtractRateLimitHint(not_null<QNetworkReply*> reply) {
	const auto retryAfter = QString::fromUtf8(
		reply->rawHeader("Retry-After")).trimmed();
	if (!retryAfter.isEmpty()) {
		auto ok = false;
		const auto secs = retryAfter.toLongLong(&ok);
		if (ok && secs > 0) {
			if (secs >= 3600) {
				const auto hours = (secs + 1800) / 3600;
				return u"Refresh in ~%1 hour(s)"_q.arg(hours);
			} else if (secs >= 60) {
				const auto mins = (secs + 30) / 60;
				return u"Refresh in ~%1 minute(s)"_q.arg(mins);
			}
			return u"Refresh in %1 second(s)"_q.arg(secs);
		}
		return u"Refresh at %1"_q.arg(retryAfter);
	}
	static constexpr auto kResetHeaders = std::array{
		"X-RateLimit-Reset",
		"x-ratelimit-reset-requests",
		"x-ratelimit-reset-tokens",
		"anthropic-ratelimit-requests-reset",
		"anthropic-ratelimit-tokens-reset",
	};
	for (const auto *header : kResetHeaders) {
		const auto val = QString::fromUtf8(reply->rawHeader(header)).trimmed();
		if (!val.isEmpty()) {
			return u"Reset: %1"_q.arg(val);
		}
	}
	return QString();
}

[[nodiscard]] QString ExtractJsonErrorField(const QJsonObject &obj) {
	const auto errVal = obj.value(u"error"_q);
	if (errVal.isString()) {
		return errVal.toString().trimmed();
	}
	if (errVal.isObject()) {
		const auto errObj = errVal.toObject();
		auto msg = errObj.value(u"message"_q).toString().trimmed();
		if (!msg.isEmpty()) {
			return msg;
		}
		msg = errObj.value(u"status"_q).toString().trimmed();
		if (!msg.isEmpty()) {
			return msg;
		}
	}
	for (const auto *key : { "message", "detail" }) {
		const auto val = obj.value(QLatin1String(key)).toString().trimmed();
		if (!val.isEmpty()) {
			return val;
		}
	}
	return QString();
}

[[nodiscard]] QString ExtractProviderErrorMessage(
		const ProviderMeta &meta,
		not_null<QNetworkReply*> reply,
		const QByteArray &body,
		int statusCode) {
	QString message;
	if (!body.isEmpty()) {
		QJsonParseError parseError{};
		const auto doc = QJsonDocument::fromJson(body, &parseError);
		if (parseError.error == QJsonParseError::NoError) {
			if (doc.isObject()) {
				message = ExtractJsonErrorField(doc.object());
			} else if (doc.isArray() && !doc.array().isEmpty()) {
				const auto first = doc.array().first();
				if (first.isObject()) {
					message = ExtractJsonErrorField(first.toObject());
				}
			}
		} else {
			message = QString::fromUtf8(body).trimmed();
		}
	}
	if (message.isEmpty()) {
		message = reply->errorString().trimmed();
	}
	const auto providerName = QString::fromLatin1(meta.name);
	if (statusCode == 401
		&& (message.isEmpty()
			|| message.compare(u"Unauthorized"_q, Qt::CaseInsensitive) == 0)) {
		message = u"Unauthorized (401): Invalid %1 API key."_q.arg(providerName);
	} else if (statusCode == 429 || statusCode == 402) {
		const auto hint = ExtractRateLimitHint(reply);
		if (!hint.isEmpty() && !message.contains(hint, Qt::CaseInsensitive)) {
			message = message.isEmpty()
				? hint
				: u"%1 (%2)"_q.arg(message, hint);
		}
	}
	return message.isEmpty()
		? u"%1 request failed (HTTP %2)."_q.arg(providerName).arg(statusCode)
		: message;
}

[[nodiscard]] QByteArray BuildPayloadAndHeaders(
		const ProviderMeta &meta,
		const ChatRequest &req,
		const QString &model,
		const QString &apiKey,
		QNetworkRequest &outNetReq) {
	outNetReq.setHeader(
		QNetworkRequest::ContentTypeHeader,
		u"application/json"_q);
	outNetReq.setRawHeader(
		QByteArrayLiteral("Accept"),
		QByteArrayLiteral("application/json"));

	const auto systemPrompt = req.systemPrompt.trimmed();
	QJsonObject payload;

	switch (meta.protocol) {
	case WireProtocol::OllamaChat:
	case WireProtocol::OpenAiChat: {
		if (!apiKey.isEmpty()) {
			outNetReq.setRawHeader(
				QByteArrayLiteral("Authorization"),
				QByteArrayLiteral("Bearer ") + apiKey.toUtf8());
		}
		QJsonArray messages;
		if (!systemPrompt.isEmpty()) {
			QJsonObject sys;
			sys.insert(u"role"_q, u"system"_q);
			sys.insert(u"content"_q, systemPrompt);
			messages.append(sys);
		}
		QJsonObject usr;
		usr.insert(u"role"_q, u"user"_q);
		usr.insert(u"content"_q, req.userPrompt);
		messages.append(usr);
		payload.insert(u"model"_q, model);
		payload.insert(u"messages"_q, messages);
		payload.insert(u"stream"_q, false);
		break;
	}
	case WireProtocol::AnthropicMessages: {
		outNetReq.setRawHeader(
			QByteArrayLiteral("x-api-key"),
			apiKey.toUtf8());
		outNetReq.setRawHeader(
			QByteArrayLiteral("anthropic-version"),
			QByteArrayLiteral("2023-06-01"));
		payload.insert(u"model"_q, model);
		payload.insert(u"max_tokens"_q, 2048);
		if (!systemPrompt.isEmpty()) {
			payload.insert(u"system"_q, systemPrompt);
		}
		QJsonArray messages;
		QJsonObject usr;
		usr.insert(u"role"_q, u"user"_q);
		usr.insert(u"content"_q, req.userPrompt);
		messages.append(usr);
		payload.insert(u"messages"_q, messages);
		break;
	}
	case WireProtocol::GeminiGenerateContent: {
		outNetReq.setRawHeader(
			QByteArrayLiteral("x-goog-api-key"),
			apiKey.toUtf8());
		if (!systemPrompt.isEmpty()) {
			QJsonObject sysPart;
			sysPart.insert(u"text"_q, systemPrompt);
			QJsonArray sysParts;
			sysParts.append(sysPart);
			QJsonObject sysInstr;
			sysInstr.insert(u"parts"_q, sysParts);
			payload.insert(u"system_instruction"_q, sysInstr);
		}
		QJsonObject usrPart;
		usrPart.insert(u"text"_q, req.userPrompt);
		QJsonArray usrParts;
		usrParts.append(usrPart);
		QJsonObject usrContent;
		usrContent.insert(u"role"_q, u"user"_q);
		usrContent.insert(u"parts"_q, usrParts);
		QJsonArray contents;
		contents.append(usrContent);
		payload.insert(u"contents"_q, contents);
		break;
	}
	case WireProtocol::None:
		break;
	}

	return QJsonDocument(payload).toJson(QJsonDocument::Compact);
}

[[nodiscard]] QString ExtractReplyText(
		const ProviderMeta &meta,
		const QJsonObject &obj,
		QString *outError) {
	switch (meta.protocol) {
	case WireProtocol::OllamaChat: {
		return obj.value(u"message"_q)
			.toObject()
			.value(u"content"_q)
			.toString()
			.trimmed();
	}
	case WireProtocol::OpenAiChat: {
		const auto choices = obj.value(u"choices"_q).toArray();
		if (choices.isEmpty()) {
			return QString();
		}
		const auto message = choices.first().toObject().value(u"message"_q).toObject();
		const auto contentVal = message.value(u"content"_q);
		if (contentVal.isString()) {
			return contentVal.toString().trimmed();
		}
		if (contentVal.isArray()) {
			QString joined;
			for (const auto &part : contentVal.toArray()) {
				const auto t = part.toObject().value(u"text"_q).toString();
				if (!t.isEmpty()) {
					joined += t;
				}
			}
			return joined.trimmed();
		}
		const auto refusal = message.value(u"refusal"_q).toString().trimmed();
		if (!refusal.isEmpty() && outError) {
			*outError = refusal;
		}
		return QString();
	}
	case WireProtocol::AnthropicMessages: {
		QString joined;
		for (const auto &block : obj.value(u"content"_q).toArray()) {
			const auto blockObj = block.toObject();
			const auto text = blockObj.value(u"text"_q).toString();
			if (!text.isEmpty()) {
				joined += text;
			}
		}
		return joined.trimmed();
	}
	case WireProtocol::GeminiGenerateContent: {
		const auto candidates = obj.value(u"candidates"_q).toArray();
		if (candidates.isEmpty()) {
			const auto blockReason = obj.value(u"promptFeedback"_q)
				.toObject()
				.value(u"blockReason"_q)
				.toString()
				.trimmed();
			if (!blockReason.isEmpty() && outError) {
				*outError = u"Blocked by Google Gemini (%1)."_q.arg(blockReason);
			}
			return QString();
		}
		QString joined;
		const auto parts = candidates.first()
			.toObject()
			.value(u"content"_q)
			.toObject()
			.value(u"parts"_q)
			.toArray();
		for (const auto &part : parts) {
			const auto text = part.toObject().value(u"text"_q).toString();
			if (!text.isEmpty()) {
				joined += text;
			}
		}
		return joined.trimmed();
	}
	case WireProtocol::None:
		return QString();
	}
	return QString();
}

void AttachTimeout(not_null<QNetworkReply*> reply, int timeoutMs) {
	const auto timer = new QTimer(reply);
	timer->setSingleShot(true);
	timer->setInterval(timeoutMs);
	QObject::connect(timer, &QTimer::timeout, reply, [reply] {
		if (reply->isRunning()) {
			reply->setProperty("ayu_timed_out", true);
			reply->abort();
		}
	});
	timer->start();
}

} // namespace

Client &Client::instance() {
	static Client inst;
	return inst;
}

Client::Client(QObject *parent)
: QObject(parent) {
}

uint64 Client::requestFromSettings(
		const QString &systemPrompt,
		const QString &userPrompt,
		Fn<void(QString)> done,
		Fn<void(QString)> fail) {
	const auto &settings = AyuSettings::getInstance();
	const auto provider = settings.aiProvider();
	return requestChat(
		{
			.provider = provider,
			.model = settings.aiModel(provider),
			.apiKey = settings.aiApiKey(provider),
			.customEndpoint = settings.aiCustomEndpoint(),
			.systemPrompt = systemPrompt,
			.userPrompt = userPrompt,
		},
		std::move(done),
		std::move(fail));
}

uint64 Client::requestChat(
		const ChatRequest &req,
		Fn<void(QString)> done,
		Fn<void(QString)> fail) {
	const auto &meta = MetaFor(req.provider);
	if (meta.protocol == WireProtocol::None) {
		if (fail) {
			fail(u"AI provider is disabled. Select a provider in AyuGram Preferences -> AI Settings."_q);
		}
		return 0;
	}
	const auto apiKey = req.apiKey.trimmed();
	if (meta.requiresApiKey && apiKey.isEmpty()) {
		if (fail) {
			fail(u"%1 API key is not configured. Open AyuGram Preferences -> AI Settings to check and save your key."_q
				.arg(QString::fromLatin1(meta.name)));
		}
		return 0;
	}
	const auto model = req.model.trimmed().isEmpty()
		? QString::fromLatin1(meta.defaultModel)
		: req.model.trimmed();
	if (model.isEmpty()) {
		if (fail) {
			fail(u"No AI model is selected for %1."_q
				.arg(QString::fromLatin1(meta.name)));
		}
		return 0;
	}

	const auto url = ResolveEndpointUrl(meta, model, req.customEndpoint);
	if (!url.isValid()) {
		if (fail) {
			fail(u"Invalid endpoint URL for %1. Check your Custom Endpoint URL in AI Settings."_q
				.arg(QString::fromLatin1(meta.name)));
		}
		return 0;
	}

	QNetworkRequest netReq(url);
	const auto bodyBytes = BuildPayloadAndHeaders(meta, req, model, apiKey, netReq);
	const auto providerName = QString::fromLatin1(meta.name);

	const auto requestId = _nextRequestId++;
	const auto reply = QPointer<QNetworkReply>(_nam.post(netReq, bodyBytes));
	_activeReplies.emplace(requestId, reply);
	AttachTimeout(reply.data(), kChatTimeoutMs);

	QObject::connect(
		reply.data(),
		&QNetworkReply::finished,
		this,
		[=, done = std::move(done), fail = std::move(fail)]() mutable {
			_activeReplies.remove(requestId);
			if (!reply) {
				return;
			}
			const auto guard = std::unique_ptr<QNetworkReply, void(*)(QNetworkReply*)>(
				reply.data(),
				[](QNetworkReply *r) { r->deleteLater(); });
			if (reply->property("ayu_cancelled").toBool()) {
				return;
			}
			if (reply->property("ayu_timed_out").toBool()) {
				if (fail) {
					fail(u"Request timed out while contacting %1."_q.arg(providerName));
				}
				return;
			}
			const auto statusCode = reply->attribute(
				QNetworkRequest::HttpStatusCodeAttribute).toInt();
			const auto body = reply->readAll();
			if (reply->error() != QNetworkReply::NoError || statusCode < 200 || statusCode >= 300) {
				if (fail) {
					fail(ExtractProviderErrorMessage(meta, reply.data(), body, statusCode));
				}
				return;
			}
			QJsonParseError parseError{};
			const auto doc = QJsonDocument::fromJson(body, &parseError);
			if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
				if (fail) {
					fail(u"Invalid JSON response from %1."_q.arg(providerName));
				}
				return;
			}
			const auto obj = doc.object();
			if (obj.contains(u"error"_q)) {
				if (fail) {
					fail(ExtractProviderErrorMessage(meta, reply.data(), body, statusCode));
				}
				return;
			}
			QString extractedErr;
			const auto content = ExtractReplyText(meta, obj, &extractedErr);
			if (content.isEmpty()) {
				if (fail) {
					fail(extractedErr.isEmpty()
						? u"Empty response from %1."_q.arg(providerName)
						: extractedErr);
				}
				return;
			}
			if (done) {
				done(content);
			}
		});

	return requestId;
}

void Client::cancel(uint64 requestId) {
	if (!requestId) {
		return;
	}
	if (const auto it = _activeReplies.find(requestId); it != end(_activeReplies)) {
		const auto reply = it->second;
		_activeReplies.erase(it);
		if (reply && reply->isRunning()) {
			reply->setProperty("ayu_cancelled", true);
			reply->abort();
		}
	}
}

void Client::checkConfiguration(
		AiProvider provider,
		const QString &apiKey,
		const QString &model,
		const QString &customEndpoint,
		Fn<void()> done,
		Fn<void(QString)> fail) {
	requestChat(
		{
			.provider = provider,
			.model = model.trimmed().isEmpty()
				? ProviderDefaultModel(provider)
				: model.trimmed(),
			.apiKey = apiKey,
			.customEndpoint = customEndpoint,
			.userPrompt = u"Reply with OK."_q,
		},
		[done = std::move(done)](const QString &) {
			if (done) {
				done();
			}
		},
		std::move(fail));
}

void Client::checkApiKey(
		const QString &apiKey,
		const QString &model,
		Fn<void()> done,
		Fn<void(QString)> fail) {
	checkConfiguration(
		AiProvider::OllamaCloud,
		apiKey,
		model,
		QString(),
		std::move(done),
		std::move(fail));
}

const std::vector<AiProvider> &AllProviders() {
	static const auto kList = [] {
		std::vector<AiProvider> result;
		result.reserve(kProviderTable.size());
		for (const auto &entry : kProviderTable) {
			result.push_back(entry.provider);
		}
		return result;
	}();
	return kList;
}

QString ProviderName(AiProvider provider) {
	return QString::fromLatin1(MetaFor(provider).name);
}

QString ProviderDefaultEndpoint(AiProvider provider) {
	return QString::fromLatin1(MetaFor(provider).endpoint);
}

QString ProviderDefaultModel(AiProvider provider) {
	return QString::fromLatin1(MetaFor(provider).defaultModel);
}

std::vector<QString> ProviderRecommendedModels(AiProvider provider) {
	const auto &meta = MetaFor(provider);
	std::vector<QString> result;
	result.reserve(meta.recommendedModels.size());
	for (const auto *m : meta.recommendedModels) {
		if (m && *m) {
			result.push_back(QString::fromLatin1(m));
		}
	}
	return result;
}

QString ProviderApiKeyPlaceholder(AiProvider provider) {
	return QString::fromLatin1(MetaFor(provider).keyPlaceholder);
}

bool ProviderRequiresApiKey(AiProvider provider) {
	return MetaFor(provider).requiresApiKey;
}

bool ProviderUsesCustomEndpoint(AiProvider provider) {
	return MetaFor(provider).customEndpoint;
}

QString DefaultOllamaModel() {
	return ProviderDefaultModel(AiProvider::OllamaCloud);
}

std::vector<QString> RecommendedOllamaModels() {
	return ProviderRecommendedModels(AiProvider::OllamaCloud);
}

QString BuildPolishPrompt() {
	return u"Rewrite the user's message so it is grammatically correct, clear, natural, friendly, and professional while keeping the exact original meaning, intent, and language. Output ONLY the rewritten message text with no quotes, markdown fences, or explanations."_q;
}

} // namespace Ayu::Ai
