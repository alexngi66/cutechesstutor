/*
    This file is part of Cute Chess.

    Cute Chess is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    Cute Chess is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Cute Chess.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "tutor/llmclient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>

LlmClient::LlmClient(QObject* parent)
	: QObject(parent),
	  m_nam(new QNetworkAccessManager(this)),
	  m_activeReply(nullptr),
	  m_modelsReply(nullptr),
	  m_geminiModelsReply(nullptr),
	  m_claudeModelsReply(nullptr),
	  m_nextRequestId(1),
	  m_activeRequestId(0),
	  m_cancelled(false),
	  m_gotFirstTextChunk(false)
{
}

LlmClient::~LlmClient()
{
	cancel();
	if (m_modelsReply)
	{
		m_modelsReply->disconnect(this);
		m_modelsReply->abort();
		m_modelsReply->deleteLater();
		m_modelsReply = nullptr;
	}
	if (m_geminiModelsReply)
	{
		m_geminiModelsReply->disconnect(this);
		m_geminiModelsReply->abort();
		m_geminiModelsReply->deleteLater();
		m_geminiModelsReply = nullptr;
	}
	if (m_claudeModelsReply)
	{
		m_claudeModelsReply->disconnect(this);
		m_claudeModelsReply->abort();
		m_claudeModelsReply->deleteLater();
		m_claudeModelsReply = nullptr;
	}
}

LlmUsageStats LlmClient::lastUsageStats() const
{
	return m_lastStats;
}

QString LlmClient::normalizeBaseUrl(const QString& url)
{
	QString trimmed = url.trimmed();
	while (trimmed.endsWith('/'))
		trimmed.chop(1);
	if (trimmed.isEmpty())
		trimmed = QStringLiteral("http://localhost:11434");
	return trimmed;
}

QByteArray LlmClient::buildOllamaRequestBody(const QString& model,
					     const QList<LlmMessage>& messages,
					     double temperature,
					     const QString& thinkingMode)
{
	QJsonArray msgArray;
	for (const auto& msg : messages)
	{
		QJsonObject obj;
		obj.insert(QStringLiteral("role"), msg.role);
		obj.insert(QStringLiteral("content"), msg.content);
		msgArray.append(obj);
	}

	QJsonObject options;
	options.insert(QStringLiteral("temperature"), temperature);

	QJsonObject root;
	root.insert(QStringLiteral("model"), model);
	root.insert(QStringLiteral("messages"), msgArray);
	root.insert(QStringLiteral("stream"), true);
	root.insert(QStringLiteral("options"), options);

	const QString mode = thinkingMode.trimmed().toLower();
	if (mode == QLatin1String("off"))
		root.insert(QStringLiteral("think"), false);
	else if (mode == QLatin1String("low")
	     ||  mode == QLatin1String("medium")
	     ||  mode == QLatin1String("high"))
		root.insert(QStringLiteral("think"), mode);

	return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QByteArray LlmClient::buildGeminiRequestBody(const QList<LlmMessage>& messages,
					     double temperature,
					     const QString& model,
					     const QString& thinkingMode)
{
	QStringList systemParts;
	QJsonArray contents;

	for (const auto& msg : messages)
	{
		if (msg.role == QLatin1String("system"))
		{
			if (!msg.content.isEmpty())
				systemParts.append(msg.content);
			continue;
		}

		QString role = (msg.role == QLatin1String("assistant"))
			? QStringLiteral("model")
			: QStringLiteral("user");

		QJsonObject part;
		part.insert(QStringLiteral("text"), msg.content);

		QJsonArray parts;
		parts.append(part);

		QJsonObject entry;
		entry.insert(QStringLiteral("role"), role);
		entry.insert(QStringLiteral("parts"), parts);
		contents.append(entry);
	}

	QJsonObject genConfig;
	genConfig.insert(QStringLiteral("temperature"), temperature);

	const QString mode = thinkingMode.trimmed().toLower();
	if (!mode.isEmpty() && mode != QLatin1String("default") && !model.trimmed().isEmpty())
	{
		static const QRegularExpression kGemini3PlusRe(
			QStringLiteral("gemini-([3-9]|[1-9][0-9])"),
			QRegularExpression::CaseInsensitiveOption);

		QJsonObject thinkingCfg;
		if (model.contains(QLatin1String("gemini-2.5"), Qt::CaseInsensitive))
		{
			int budget = -1;
			if (mode == QLatin1String("off"))
				budget = model.contains(QLatin1String("pro"), Qt::CaseInsensitive) ? 128 : 0;
			else if (mode == QLatin1String("low"))
				budget = 1024;
			else if (mode == QLatin1String("medium"))
				budget = 4096;
			else if (mode == QLatin1String("high"))
				budget = 12288;
			if (budget >= 0)
				thinkingCfg.insert(QStringLiteral("thinkingBudget"), budget);
		}
		else if (kGemini3PlusRe.match(model).hasMatch())
		{
			QString level;
			if (mode == QLatin1String("off"))
				level = QStringLiteral("minimal");
			else if (mode == QLatin1String("low")
			     ||  mode == QLatin1String("medium")
			     ||  mode == QLatin1String("high"))
				level = mode;
			if (!level.isEmpty())
				thinkingCfg.insert(QStringLiteral("thinkingLevel"), level);
		}

		if (!thinkingCfg.isEmpty())
			genConfig.insert(QStringLiteral("thinkingConfig"), thinkingCfg);
	}

	QJsonObject root;
	if (!systemParts.isEmpty())
	{
		QJsonObject sysPart;
		sysPart.insert(QStringLiteral("text"), systemParts.join(QStringLiteral("\n\n")));
		QJsonArray sysPartsArr;
		sysPartsArr.append(sysPart);
		QJsonObject sysObj;
		sysObj.insert(QStringLiteral("parts"), sysPartsArr);
		root.insert(QStringLiteral("systemInstruction"), sysObj);
	}
	root.insert(QStringLiteral("contents"), contents);
	root.insert(QStringLiteral("generationConfig"), genConfig);

	return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QByteArray LlmClient::buildClaudeRequestBody(const QString& model,
					     const QList<LlmMessage>& messages,
					     double temperature,
					     const QString& thinkingMode)
{
	QStringList systemParts;
	QJsonArray msgArray;

	for (const auto& msg : messages)
	{
		if (msg.role == QLatin1String("system"))
		{
			if (!msg.content.isEmpty())
				systemParts.append(msg.content);
			continue;
		}

		const QString role = (msg.role == QLatin1String("assistant"))
			? QStringLiteral("assistant")
			: QStringLiteral("user");
		QJsonObject entry;
		entry.insert(QStringLiteral("role"), role);
		entry.insert(QStringLiteral("content"), msg.content);
		msgArray.append(entry);
	}

	QJsonObject root;
	root.insert(QStringLiteral("model"), model);
	root.insert(QStringLiteral("stream"), true);
	if (!systemParts.isEmpty())
		root.insert(QStringLiteral("system"), systemParts.join(QStringLiteral("\n\n")));
	root.insert(QStringLiteral("messages"), msgArray);

	const QString mode = thinkingMode.trimmed().toLower();
	int thinkingBudget = 0;
	if (mode == QLatin1String("low"))
		thinkingBudget = 1024;
	else if (mode == QLatin1String("medium"))
		thinkingBudget = 4096;
	else if (mode == QLatin1String("high"))
		thinkingBudget = 10240;

	if (thinkingBudget > 0)
	{
		QJsonObject thinking;
		thinking.insert(QStringLiteral("type"), QStringLiteral("enabled"));
		thinking.insert(QStringLiteral("budget_tokens"), thinkingBudget);
		root.insert(QStringLiteral("thinking"), thinking);
		root.insert(QStringLiteral("max_tokens"), thinkingBudget + 1024);
		// Anthropic requires temperature to be omitted (default 1.0) when extended thinking is enabled.
	}
	else
	{
		root.insert(QStringLiteral("max_tokens"), 1024);
		root.insert(QStringLiteral("temperature"), qBound(0.0, temperature, 1.0));
	}

	return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QString LlmClient::parseClaudeSseData(const QByteArray& data,
				      bool* isThinking,
				      LlmUsageStats* usageOut)
{
	if (isThinking)
		*isThinking = false;

	const QByteArray trimmed = data.trimmed();
	if (trimmed.isEmpty() || trimmed == "[DONE]")
		return QString();

	QJsonParseError err;
	const QJsonDocument doc = QJsonDocument::fromJson(trimmed, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject())
		return QString();

	const QJsonObject root = doc.object();
	const QString type = root.value(QStringLiteral("type")).toString();

	if (type == QLatin1String("message_start"))
	{
		if (usageOut)
		{
			const QJsonObject usage = root.value(QStringLiteral("message")).toObject()
				.value(QStringLiteral("usage")).toObject();
			if (usage.contains(QStringLiteral("input_tokens")))
				usageOut->promptTokens = usage.value(QStringLiteral("input_tokens")).toInt();
		}
		return QString();
	}

	if (type == QLatin1String("message_delta"))
	{
		if (usageOut)
		{
			const QJsonObject usage = root.value(QStringLiteral("usage")).toObject();
			if (usage.contains(QStringLiteral("output_tokens")))
				usageOut->outputTokens = usage.value(QStringLiteral("output_tokens")).toInt();
		}
		return QString();
	}

	if (type == QLatin1String("content_block_delta"))
	{
		const QJsonObject delta = root.value(QStringLiteral("delta")).toObject();
		const QString deltaType = delta.value(QStringLiteral("type")).toString();
		if (deltaType == QLatin1String("thinking_delta"))
		{
			if (isThinking)
				*isThinking = true;
			return QString();
		}
		if (deltaType == QLatin1String("text_delta"))
			return delta.value(QStringLiteral("text")).toString();
	}

	return QString();
}

QString LlmClient::parseOllamaChunkLine(const QByteArray& line,
					bool* done,
					bool* isThinking,
					LlmUsageStats* usageOut)
{
	if (done)
		*done = false;
	if (isThinking)
		*isThinking = false;

	const QByteArray trimmed = line.trimmed();
	if (trimmed.isEmpty())
		return QString();

	QJsonParseError err;
	const QJsonDocument doc = QJsonDocument::fromJson(trimmed, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject())
		return QString();

	const QJsonObject obj = doc.object();
	if (done && obj.value(QStringLiteral("done")).toBool())
		*done = true;

	if (usageOut)
	{
		if (obj.contains(QStringLiteral("prompt_eval_count")))
			usageOut->promptTokens = obj.value(QStringLiteral("prompt_eval_count")).toInt();
		if (obj.contains(QStringLiteral("eval_count")))
			usageOut->outputTokens = obj.value(QStringLiteral("eval_count")).toInt();
	}

	const QJsonObject msgObj = obj.value(QStringLiteral("message")).toObject();
	if (!msgObj.isEmpty())
	{
		const QString content = msgObj.value(QStringLiteral("content")).toString();
		const QString thinking = msgObj.value(QStringLiteral("thinking")).toString();
		if (isThinking && content.isEmpty() && !thinking.isEmpty())
			*isThinking = true;
		return content;
	}

	return obj.value(QStringLiteral("response")).toString();
}

QString LlmClient::parseGeminiSseData(const QByteArray& data,
				      bool* isThinking,
				      LlmUsageStats* usageOut)
{
	if (isThinking)
		*isThinking = false;

	const QByteArray trimmed = data.trimmed();
	if (trimmed.isEmpty() || trimmed == "[DONE]")
		return QString();

	QJsonParseError err;
	const QJsonDocument doc = QJsonDocument::fromJson(trimmed, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject())
		return QString();

	const QJsonObject root = doc.object();
	if (usageOut && root.contains(QStringLiteral("usageMetadata")))
	{
		const QJsonObject um = root.value(QStringLiteral("usageMetadata")).toObject();
		usageOut->promptTokens = um.value(QStringLiteral("promptTokenCount")).toInt();
		usageOut->outputTokens = um.value(QStringLiteral("candidatesTokenCount")).toInt();
		usageOut->thoughtTokens = um.value(QStringLiteral("thoughtsTokenCount")).toInt();
		usageOut->hasThoughtCount = true;
	}

	const QJsonArray candidates = root.value(QStringLiteral("candidates")).toArray();
	if (candidates.isEmpty())
		return QString();

	const QJsonObject content = candidates.first().toObject().value(QStringLiteral("content")).toObject();
	const QJsonArray parts = content.value(QStringLiteral("parts")).toArray();

	QString text;
	bool sawThought = false;
	for (const auto& p : parts)
	{
		const QJsonObject po = p.toObject();
		if (po.value(QStringLiteral("thought")).toBool())
		{
			sawThought = true;
			continue;
		}
		text += po.value(QStringLiteral("text")).toString();
	}
	if (isThinking && sawThought && text.isEmpty())
		*isThinking = true;
	return text;
}

QString LlmClient::extractErrorMessage(const QByteArray& body, const QString& fallback)
{
	if (!body.trimmed().isEmpty())
	{
		QJsonParseError err;
		const QJsonDocument doc = QJsonDocument::fromJson(body, &err);
		if (err.error == QJsonParseError::NoError && doc.isObject())
		{
			const QJsonObject obj = doc.object();
			const QJsonValue errVal = obj.value(QStringLiteral("error"));
			if (errVal.isString() && !errVal.toString().isEmpty())
				return errVal.toString();
			if (errVal.isObject())
			{
				const QString msg = errVal.toObject().value(QStringLiteral("message")).toString();
				if (!msg.isEmpty())
					return msg;
			}
		}
	}
	return fallback;
}

void LlmClient::cancel()
{
	m_cancelled = true;
	m_streamBuffer.clear();
	if (m_activeReply)
	{
		QNetworkReply* reply = m_activeReply;
		m_activeReply = nullptr;
		reply->disconnect(this);
		reply->abort();
		reply->deleteLater();
	}
}

int LlmClient::sendChat(const TutorSettings& settings, const QList<LlmMessage>& messages)
{
	cancel();

	const int requestId = m_nextRequestId++;
	m_activeRequestId = requestId;
	m_activeProvider = settings.llmProvider;
	m_streamBuffer.clear();
	m_accumulatedText.clear();
	m_cancelled = false;
	m_lastStats = LlmUsageStats();
	m_gotFirstTextChunk = false;
	m_requestTimer.start();

	QNetworkRequest req;
	req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
	// Avoid Qt 6.4 HTTP/2 SSE connection-reuse stalls on subsequent moves.
	req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
	req.setTransferTimeout(60000);

	QByteArray payload;

	if (settings.llmProvider == QLatin1String("gemini"))
	{
		QString apiKey = settings.geminiApiKey.trimmed();
		if (apiKey.isEmpty())
			apiKey = qEnvironmentVariable("GEMINI_API_KEY").trimmed();

		if (apiKey.isEmpty())
		{
			emit errorOccurred(requestId,
				tr("Gemini API key is missing. Set it in Settings -> Tutor (HA) or export GEMINI_API_KEY."));
			return requestId;
		}

		const QString model = settings.geminiModel.trimmed().isEmpty()
			? QStringLiteral("gemini-2.5-flash")
			: settings.geminiModel.trimmed();

		const QUrl url(QStringLiteral("https://generativelanguage.googleapis.com/v1beta/models/%1:streamGenerateContent?alt=sse")
			       .arg(QString::fromLatin1(QUrl::toPercentEncoding(model))));
		req.setUrl(url);
		req.setRawHeader("x-goog-api-key", apiKey.toUtf8());
		payload = buildGeminiRequestBody(messages, settings.temperature, model, settings.thinkingMode);
	}
	else if (settings.llmProvider == QLatin1String("claude"))
	{
		QString apiKey = settings.claudeApiKey.trimmed();
		if (apiKey.isEmpty())
			apiKey = qEnvironmentVariable("ANTHROPIC_API_KEY").trimmed();

		if (apiKey.isEmpty())
		{
			emit errorOccurred(requestId,
				tr("Claude API key is missing. Set it in Settings -> Tutor (HA) or export ANTHROPIC_API_KEY."));
			return requestId;
		}

		const QString model = settings.claudeModel.trimmed().isEmpty()
			? QStringLiteral("claude-sonnet-4-5")
			: settings.claudeModel.trimmed();

		req.setUrl(QUrl(QStringLiteral("https://api.anthropic.com/v1/messages")));
		req.setRawHeader("x-api-key", apiKey.toUtf8());
		req.setRawHeader("anthropic-version", "2023-06-01");
		payload = buildClaudeRequestBody(model, messages, settings.temperature, settings.thinkingMode);
	}
	else
	{
		const QString model = settings.ollamaModel.trimmed();
		if (model.isEmpty())
		{
			emit errorOccurred(requestId,
				tr("Ollama model name is empty. Configure it in Settings -> Tutor (HA)."));
			return requestId;
		}

		const QString baseUrl = normalizeBaseUrl(settings.ollamaUrl);
		const QUrl url(baseUrl + QStringLiteral("/api/chat"));
		if (!url.isValid())
		{
			emit errorOccurred(requestId, tr("Invalid Ollama server URL: %1").arg(baseUrl));
			return requestId;
		}

		req.setUrl(url);
		payload = buildOllamaRequestBody(model, messages, settings.temperature, settings.thinkingMode);
	}

	QString modelUsed;
	if (settings.llmProvider == QLatin1String("gemini"))
		modelUsed = settings.geminiModel.trimmed().isEmpty() ? QStringLiteral("gemini-2.5-flash") : settings.geminiModel.trimmed();
	else if (settings.llmProvider == QLatin1String("claude"))
		modelUsed = settings.claudeModel.trimmed().isEmpty() ? QStringLiteral("claude-sonnet-4-5") : settings.claudeModel.trimmed();
	else
		modelUsed = settings.ollamaModel.trimmed();
	emit debugMessage(QStringLiteral("[LLM->] %1 model=%2 think=%3 http1.1")
		.arg(settings.llmProvider, modelUsed, settings.thinkingMode));

	m_activeReply = m_nam->post(req, payload);
	connect(m_activeReply, &QNetworkReply::readyRead, this, &LlmClient::onChatReadyRead);
	connect(m_activeReply, &QNetworkReply::finished, this, &LlmClient::onChatFinished);
	return requestId;
}

void LlmClient::fetchOllamaModels(const QString& baseUrl)
{
	if (m_modelsReply)
	{
		m_modelsReply->disconnect(this);
		m_modelsReply->abort();
		m_modelsReply->deleteLater();
		m_modelsReply = nullptr;
	}

	const QUrl url(normalizeBaseUrl(baseUrl) + QStringLiteral("/api/tags"));
	if (!url.isValid())
	{
		emit ollamaModelsFetched(QStringList(), tr("Invalid Ollama URL."));
		return;
	}

	QNetworkRequest req(url);
	req.setTransferTimeout(5000);
	m_modelsReply = m_nam->get(req);
	connect(m_modelsReply, &QNetworkReply::finished, this, &LlmClient::onModelsFinished);
}

void LlmClient::onModelsFinished()
{
	QNetworkReply* reply = m_modelsReply;
	m_modelsReply = nullptr;
	if (!reply)
		return;
	reply->deleteLater();

	if (reply->error() != QNetworkReply::NoError)
	{
		const QByteArray body = reply->readAll();
		emit ollamaModelsFetched(QStringList(), extractErrorMessage(body, reply->errorString()));
		return;
	}

	const QByteArray body = reply->readAll();
	QJsonParseError err;
	const QJsonDocument doc = QJsonDocument::fromJson(body, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject())
	{
		emit ollamaModelsFetched(QStringList(), tr("Unexpected response from Ollama server."));
		return;
	}

	QStringList models;
	const QJsonArray arr = doc.object().value(QStringLiteral("models")).toArray();
	for (const auto& item : arr)
	{
		const QString name = item.toObject().value(QStringLiteral("name")).toString();
		if (!name.isEmpty())
			models.append(name);
	}
	models.sort(Qt::CaseInsensitive);
	emit ollamaModelsFetched(models, QString());
}

QStringList LlmClient::parseGeminiModelsResponse(const QByteArray& body)
{
	QJsonParseError err;
	const QJsonDocument doc = QJsonDocument::fromJson(body, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject())
		return QStringList();

	QStringList models;
	const QJsonArray arr = doc.object().value(QStringLiteral("models")).toArray();
	for (const auto& item : arr)
	{
		const QJsonObject obj = item.toObject();
		const QJsonArray methods = obj.value(QStringLiteral("supportedGenerationMethods")).toArray();
		bool supportsGenerate = false;
		for (const auto& m : methods)
		{
			if (m.toString() == QLatin1String("generateContent"))
			{
				supportsGenerate = true;
				break;
			}
		}
		if (!supportsGenerate)
			continue;

		QString name = obj.value(QStringLiteral("name")).toString().trimmed();
		if (name.startsWith(QLatin1String("models/")))
			name = name.mid(7);
		if (!name.isEmpty() && !models.contains(name, Qt::CaseInsensitive))
			models.append(name);
	}
	models.sort(Qt::CaseInsensitive);
	return models;
}

void LlmClient::fetchGeminiModels(const QString& apiKey)
{
	if (m_geminiModelsReply)
	{
		m_geminiModelsReply->disconnect(this);
		m_geminiModelsReply->abort();
		m_geminiModelsReply->deleteLater();
		m_geminiModelsReply = nullptr;
	}

	QString key = apiKey.trimmed();
	if (key.isEmpty())
		key = qEnvironmentVariable("GEMINI_API_KEY").trimmed();
	if (key.isEmpty())
	{
		emit geminiModelsFetched(QStringList(),
			tr("Enter a Gemini API key or set GEMINI_API_KEY first."));
		return;
	}

	const QUrl url(QStringLiteral("https://generativelanguage.googleapis.com/v1beta/models?pageSize=100"));
	QNetworkRequest req(url);
	req.setRawHeader("x-goog-api-key", key.toUtf8());
	req.setTransferTimeout(8000);
	m_geminiModelsReply = m_nam->get(req);
	connect(m_geminiModelsReply, &QNetworkReply::finished,
		this, &LlmClient::onGeminiModelsFinished);
}

void LlmClient::onGeminiModelsFinished()
{
	QNetworkReply* reply = m_geminiModelsReply;
	m_geminiModelsReply = nullptr;
	if (!reply)
		return;
	reply->deleteLater();

	const QByteArray body = reply->readAll();
	const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	if (reply->error() != QNetworkReply::NoError || statusCode >= 400)
	{
		const QString fallback = statusCode >= 400
			? tr("HTTP %1: %2").arg(statusCode).arg(reply->errorString())
			: reply->errorString();
		emit geminiModelsFetched(QStringList(), extractErrorMessage(body, fallback));
		return;
	}

	emit geminiModelsFetched(parseGeminiModelsResponse(body), QString());
}

QStringList LlmClient::parseClaudeModelsResponse(const QByteArray& body)
{
	QJsonParseError err;
	const QJsonDocument doc = QJsonDocument::fromJson(body, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject())
		return QStringList();

	QStringList models;
	const QJsonArray arr = doc.object().value(QStringLiteral("data")).toArray();
	for (const auto& item : arr)
	{
		const QString id = item.toObject().value(QStringLiteral("id")).toString().trimmed();
		if (!id.isEmpty() && !models.contains(id, Qt::CaseInsensitive))
			models.append(id);
	}
	models.sort(Qt::CaseInsensitive);
	return models;
}

void LlmClient::fetchClaudeModels(const QString& apiKey)
{
	if (m_claudeModelsReply)
	{
		m_claudeModelsReply->disconnect(this);
		m_claudeModelsReply->abort();
		m_claudeModelsReply->deleteLater();
		m_claudeModelsReply = nullptr;
	}

	QString key = apiKey.trimmed();
	if (key.isEmpty())
		key = qEnvironmentVariable("ANTHROPIC_API_KEY").trimmed();
	if (key.isEmpty())
	{
		emit claudeModelsFetched(QStringList(),
			tr("Enter a Claude API key or set ANTHROPIC_API_KEY first."));
		return;
	}

	const QUrl url(QStringLiteral("https://api.anthropic.com/v1/models?limit=100"));
	QNetworkRequest req(url);
	req.setRawHeader("x-api-key", key.toUtf8());
	req.setRawHeader("anthropic-version", "2023-06-01");
	req.setTransferTimeout(8000);
	m_claudeModelsReply = m_nam->get(req);
	connect(m_claudeModelsReply, &QNetworkReply::finished,
		this, &LlmClient::onClaudeModelsFinished);
}

void LlmClient::onClaudeModelsFinished()
{
	QNetworkReply* reply = m_claudeModelsReply;
	m_claudeModelsReply = nullptr;
	if (!reply)
		return;
	reply->deleteLater();

	const QByteArray body = reply->readAll();
	const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	if (reply->error() != QNetworkReply::NoError || statusCode >= 400)
	{
		const QString fallback = statusCode >= 400
			? tr("HTTP %1: %2").arg(statusCode).arg(reply->errorString())
			: reply->errorString();
		emit claudeModelsFetched(QStringList(), extractErrorMessage(body, fallback));
		return;
	}

	emit claudeModelsFetched(parseClaudeModelsResponse(body), QString());
}

void LlmClient::processStreamBuffer(bool flushAll)
{
	while (true)
	{
		int nlIdx = m_streamBuffer.indexOf('\n');
		if (nlIdx < 0)
		{
			if (!flushAll || m_streamBuffer.trimmed().isEmpty())
				break;
			nlIdx = m_streamBuffer.size();
		}

		const QByteArray line = m_streamBuffer.left(nlIdx);
		if (nlIdx < m_streamBuffer.size())
			m_streamBuffer.remove(0, nlIdx + 1);
		else
			m_streamBuffer.clear();

		QString delta;
		bool isThinking = false;
		if (m_activeProvider == QLatin1String("gemini"))
		{
			const QByteArray trimmed = line.trimmed();
			if (trimmed.startsWith("data:"))
				delta = parseGeminiSseData(trimmed.mid(5), &isThinking, &m_lastStats);
		}
		else if (m_activeProvider == QLatin1String("claude"))
		{
			const QByteArray trimmed = line.trimmed();
			if (trimmed.startsWith("data:"))
				delta = parseClaudeSseData(trimmed.mid(5), &isThinking, &m_lastStats);
		}
		else
		{
			bool done = false;
			delta = parseOllamaChunkLine(line, &done, &isThinking, &m_lastStats);
		}

		if (isThinking)
			emit thinkingActivity(m_activeRequestId);

		if (!delta.isEmpty())
		{
			if (!m_gotFirstTextChunk)
			{
				m_gotFirstTextChunk = true;
				m_lastStats.ttftMs = m_requestTimer.isValid() ? m_requestTimer.elapsed() : 0;
			}
			m_accumulatedText += delta;
			emit chunkReceived(m_activeRequestId, delta);
		}
	}
}

void LlmClient::onChatReadyRead()
{
	if (!m_activeReply || m_cancelled)
		return;
	if (m_activeReply->error() != QNetworkReply::NoError)
		return;

	m_streamBuffer.append(m_activeReply->readAll());
	processStreamBuffer(false);
}

void LlmClient::onChatFinished()
{
	QNetworkReply* reply = m_activeReply;
	m_activeReply = nullptr;
	if (!reply)
		return;

	const int requestId = m_activeRequestId;
	const bool wasCancelled = m_cancelled;
	const QByteArray remaining = reply->readAll();
	const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	const QNetworkReply::NetworkError netErr = reply->error();
	const QString errStr = reply->errorString();
	reply->deleteLater();

	if (wasCancelled || netErr == QNetworkReply::OperationCanceledError)
		return;

	if (netErr != QNetworkReply::NoError || statusCode >= 400)
	{
		const QByteArray fullBody = m_streamBuffer + remaining;
		const QString fallback = statusCode >= 400
			? tr("HTTP %1: %2").arg(statusCode).arg(errStr)
			: errStr;
		emit errorOccurred(requestId, extractErrorMessage(fullBody, fallback));
		return;
	}

	m_streamBuffer.append(remaining);
	processStreamBuffer(true);

	m_lastStats.totalMs = m_requestTimer.isValid() ? m_requestTimer.elapsed() : 0;
	if (m_lastStats.ttftMs == 0)
		m_lastStats.ttftMs = m_lastStats.totalMs;

	QString statsLine = QStringLiteral("[LLM<-] total=%1s ttft=%2s prompt=%3 out=%4")
		.arg(double(m_lastStats.totalMs) / 1000.0, 0, 'f', 1)
		.arg(double(m_lastStats.ttftMs) / 1000.0, 0, 'f', 1)
		.arg(m_lastStats.promptTokens)
		.arg(m_lastStats.outputTokens);
	if (m_lastStats.hasThoughtCount)
		statsLine += QStringLiteral(" thought=%1").arg(m_lastStats.thoughtTokens);
	emit debugMessage(statsLine);

	emit responseFinished(requestId, m_accumulatedText);
}
