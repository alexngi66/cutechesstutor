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

#ifndef LLMCLIENT_H
#define LLMCLIENT_H

#include <QByteArray>
#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include "tutor/tutortypes.h"

class QNetworkAccessManager;
class QNetworkReply;

/*!
 * \brief Streaming HTTP/JSON client supporting Ollama (local/LAN) and Google Gemini API.
 */
class LlmClient : public QObject
{
	Q_OBJECT

	public:
		explicit LlmClient(QObject* parent = nullptr);
		virtual ~LlmClient();

		/*!
		 * Starts a streaming chat completion request using \a settings and \a messages.
		 * Cancels any previous in-flight chat request. Returns the new request ID.
		 */
		int sendChat(const TutorSettings& settings, const QList<LlmMessage>& messages);

		/*! Cancels any in-flight chat request cleanly. */
		void cancel();

		/*! Queries GET <baseUrl>/api/tags to list available Ollama models. */
		void fetchOllamaModels(const QString& baseUrl);

		/*! Queries Gemini's /v1beta/models endpoint to list generateContent models. */
		void fetchGeminiModels(const QString& apiKey);

		/*! Queries Anthropic's /v1/models endpoint to list available Claude models. */
		void fetchClaudeModels(const QString& apiKey);

		/*! Returns timing and token usage metrics for the most recent chat request. */
		LlmUsageStats lastUsageStats() const;

		// Pure helpers exposed for unit testing
		static QByteArray buildOllamaRequestBody(const QString& model,
							 const QList<LlmMessage>& messages,
							 double temperature,
							 const QString& thinkingMode = QStringLiteral("default"));
		static QByteArray buildGeminiRequestBody(const QList<LlmMessage>& messages,
							 double temperature,
							 const QString& model = QString(),
							 const QString& thinkingMode = QStringLiteral("default"));
		static QByteArray buildClaudeRequestBody(const QString& model,
							 const QList<LlmMessage>& messages,
							 double temperature,
							 const QString& thinkingMode = QStringLiteral("default"));
		static QString parseOllamaChunkLine(const QByteArray& line,
						    bool* done = nullptr,
						    bool* isThinking = nullptr,
						    LlmUsageStats* usageOut = nullptr);
		static QString parseGeminiSseData(const QByteArray& data,
						  bool* isThinking = nullptr,
						  LlmUsageStats* usageOut = nullptr);
		static QString parseClaudeSseData(const QByteArray& data,
						  bool* isThinking = nullptr,
						  LlmUsageStats* usageOut = nullptr);
		static QStringList parseGeminiModelsResponse(const QByteArray& body);
		static QStringList parseClaudeModelsResponse(const QByteArray& body);

	signals:
		void chunkReceived(int requestId, const QString& deltaText);
		void thinkingActivity(int requestId);
		void responseFinished(int requestId, const QString& fullText);
		void errorOccurred(int requestId, const QString& errorMessage);
		void ollamaModelsFetched(const QStringList& models, const QString& errorMessage);
		void geminiModelsFetched(const QStringList& models, const QString& errorMessage);
		void claudeModelsFetched(const QStringList& models, const QString& errorMessage);
		void debugMessage(const QString& line);

	private slots:
		void onChatReadyRead();
		void onChatFinished();
		void onModelsFinished();
		void onGeminiModelsFinished();
		void onClaudeModelsFinished();

	private:
		void processStreamBuffer(bool flushAll);
		static QString normalizeBaseUrl(const QString& url);
		static QString extractErrorMessage(const QByteArray& body, const QString& fallback);

		QNetworkAccessManager* m_nam;
		QNetworkReply* m_activeReply;
		QNetworkReply* m_modelsReply;
		QNetworkReply* m_geminiModelsReply;
		QNetworkReply* m_claudeModelsReply;
		QString m_activeProvider;
		int m_nextRequestId;
		int m_activeRequestId;
		QByteArray m_streamBuffer;
		QString m_accumulatedText;
		bool m_cancelled;
		QElapsedTimer m_requestTimer;
		LlmUsageStats m_lastStats;
		bool m_gotFirstTextChunk;
};

#endif // LLMCLIENT_H
