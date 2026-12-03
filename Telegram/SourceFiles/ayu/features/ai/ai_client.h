// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/ayu_settings.h"
#include "base/flat_map.h"

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtNetwork/QNetworkAccessManager>

#include <vector>

class QNetworkReply;

namespace Ayu::Ai {

struct ChatRequest {
	AiProvider provider = AiProvider::OllamaCloud;
	QString model;
	QString apiKey;
	QString customEndpoint;
	QString systemPrompt;
	QString userPrompt;
};

class Client final : public QObject {
public:
	static Client &instance();

	uint64 requestChat(
		const ChatRequest &req,
		Fn<void(QString)> done,
		Fn<void(QString)> fail);

	uint64 requestFromSettings(
		const QString &systemPrompt,
		const QString &userPrompt,
		Fn<void(QString)> done,
		Fn<void(QString)> fail);

	void cancel(uint64 requestId);

	void checkConfiguration(
		AiProvider provider,
		const QString &apiKey,
		const QString &model,
		const QString &customEndpoint,
		Fn<void()> done,
		Fn<void(QString)> fail);

	void checkApiKey(
		const QString &apiKey,
		const QString &model,
		Fn<void()> done,
		Fn<void(QString)> fail);

private:
	explicit Client(QObject *parent = nullptr);

	QNetworkAccessManager _nam;
	uint64 _nextRequestId = 1;
	base::flat_map<uint64, QPointer<QNetworkReply>> _activeReplies;
};

using OllamaClient = Client;

[[nodiscard]] const std::vector<AiProvider> &AllProviders();
[[nodiscard]] QString ProviderName(AiProvider provider);
[[nodiscard]] QString ProviderDefaultEndpoint(AiProvider provider);
[[nodiscard]] QString ProviderDefaultModel(AiProvider provider);
[[nodiscard]] std::vector<QString> ProviderRecommendedModels(AiProvider provider);
[[nodiscard]] QString ProviderApiKeyPlaceholder(AiProvider provider);
[[nodiscard]] bool ProviderRequiresApiKey(AiProvider provider);
[[nodiscard]] bool ProviderUsesCustomEndpoint(AiProvider provider);

[[nodiscard]] QString DefaultOllamaModel();
[[nodiscard]] std::vector<QString> RecommendedOllamaModels();
[[nodiscard]] QString BuildPolishPrompt();

} // namespace Ayu::Ai
