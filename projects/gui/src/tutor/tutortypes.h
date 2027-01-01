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

#ifndef TUTORTYPES_H
#define TUTORTYPES_H

#include <QList>
#include <QMetaType>
#include <QSettings>
#include <QString>
#include <board/genericmove.h>
#include <engineconfiguration.h>

/*!
 * \brief A single engine-proposed candidate move for Human Augmented (HA) play.
 *
 * Scores are normalized to **White's point of view** (positive favors White,
 * negative favors Black) so the UI and LLM prompt share one unambiguous convention.
 */
struct TutorCandidate
{
	int rank = 0;                 //!< 1-based MultiPV rank (1, 2, 3...)
	int depth = 0;                //!< Search depth in plies
	int scoreCp = 0;              //!< Centipawn score (White POV)
	bool isMate = false;          //!< True if score represents forced mate
	int mateIn = 0;               //!< Mate distance in moves (White POV: +M = White mates)
	QString uciMove;              //!< First move in UCI notation (e.g. "e2e4")
	QString sanMove;              //!< First move in SAN notation (e.g. "e4")
	QString pvSan;                //!< Principal variation in SAN (up to ~8 plies)
	Chess::GenericMove genericMove; //!< GenericMove for arrows and one-click execution
	QString resultingOpening;     //!< Optional ECO opening name after playing this move

	QString formattedScore() const
	{
		if (isMate)
		{
			if (mateIn > 0)
				return QString("+M%1").arg(mateIn);
			if (mateIn < 0)
				return QString("-M%1").arg(-mateIn);
			return QStringLiteral("M0");
		}
		const double pawns = double(scoreCp) / 100.0;
		if (scoreCp > 0)
			return QString("+%1").arg(pawns, 0, 'f', 2);
		return QString::number(pawns, 'f', 2);
	}
};

Q_DECLARE_METATYPE(TutorCandidate)
Q_DECLARE_METATYPE(QList<TutorCandidate>)

/*!
 * \brief A single message in an LLM chat conversation.
 */
struct LlmMessage
{
	QString role;    //!< "system", "user", or "assistant"
	QString content; //!< Message text (plain text or Markdown)
};

/*!
 * \brief Timing and token usage statistics captured from an LLM chat request.
 */
struct LlmUsageStats
{
	int promptTokens = 0;
	int thoughtTokens = 0;
	int outputTokens = 0;
	bool hasThoughtCount = false;
	qint64 ttftMs = 0;
	qint64 totalMs = 0;
};

/*!
 * \brief Persistent settings for the Human Augmented (HA) tutor subsystem.
 */
struct TutorSettings
{
	QString advisorEngineName;
	int multiPv = 3;
	int searchDepth = 16;
	int moveTimeMs = 1500;
	int advisorThreads = 2;

	QString llmProvider = QStringLiteral("ollama"); // "ollama", "gemini", or "claude"
	QString ollamaUrl = QStringLiteral("http://localhost:11434");
	QString ollamaModel = QStringLiteral("llama3.1:8b");
	QString geminiApiKey;
	QString geminiModel = QStringLiteral("gemini-2.5-flash");
	QString claudeApiKey;
	QString claudeModel = QStringLiteral("claude-sonnet-4-5");
	QString thinkingMode = QStringLiteral("off"); // "off", "low", "medium", "high", "default"
	double temperature = 0.4;

	bool autoAnalyze = true;
	bool showHintArrows = true;
	QString skillLevel = QStringLiteral("Intermediate");
	QString customSystemPrompt; // Empty means use built-in default for skillLevel

	static TutorSettings load()
	{
		TutorSettings ts;
		QSettings s;
		s.beginGroup(QStringLiteral("tutor"));
		ts.advisorEngineName = s.value(QStringLiteral("advisor_engine"), ts.advisorEngineName).toString();
		ts.multiPv = qBound(1, s.value(QStringLiteral("multi_pv"), ts.multiPv).toInt(), 5);
		ts.searchDepth = qBound(0, s.value(QStringLiteral("search_depth"), ts.searchDepth).toInt(), 40);
		ts.moveTimeMs = qBound(0, s.value(QStringLiteral("move_time_ms"), ts.moveTimeMs).toInt(), 120000);
		ts.advisorThreads = qBound(1, s.value(QStringLiteral("advisor_threads"), ts.advisorThreads).toInt(), 16);

		ts.llmProvider = s.value(QStringLiteral("llm_provider"), ts.llmProvider).toString();
		if (ts.llmProvider != QLatin1String("ollama")
		&&  ts.llmProvider != QLatin1String("gemini")
		&&  ts.llmProvider != QLatin1String("claude"))
			ts.llmProvider = QStringLiteral("ollama");
		ts.ollamaUrl = s.value(QStringLiteral("ollama_url"), ts.ollamaUrl).toString().trimmed();
		ts.ollamaModel = s.value(QStringLiteral("ollama_model"), ts.ollamaModel).toString().trimmed();
		ts.geminiApiKey = s.value(QStringLiteral("gemini_api_key"), ts.geminiApiKey).toString().trimmed();
		ts.geminiModel = s.value(QStringLiteral("gemini_model"), ts.geminiModel).toString().trimmed();
		ts.claudeApiKey = s.value(QStringLiteral("claude_api_key"), ts.claudeApiKey).toString().trimmed();
		ts.claudeModel = s.value(QStringLiteral("claude_model"), ts.claudeModel).toString().trimmed();
		ts.thinkingMode = s.value(QStringLiteral("thinking_mode"), ts.thinkingMode).toString().trimmed().toLower();
		if (ts.thinkingMode != QLatin1String("off")
		&&  ts.thinkingMode != QLatin1String("low")
		&&  ts.thinkingMode != QLatin1String("medium")
		&&  ts.thinkingMode != QLatin1String("high")
		&&  ts.thinkingMode != QLatin1String("default"))
			ts.thinkingMode = QStringLiteral("off");
		ts.temperature = qBound(0.0, s.value(QStringLiteral("temperature"), ts.temperature).toDouble(), 1.5);

		ts.autoAnalyze = s.value(QStringLiteral("auto_analyze"), ts.autoAnalyze).toBool();
		ts.showHintArrows = s.value(QStringLiteral("show_hint_arrows"), ts.showHintArrows).toBool();
		ts.skillLevel = s.value(QStringLiteral("skill_level"), ts.skillLevel).toString();
		ts.customSystemPrompt = s.value(QStringLiteral("custom_system_prompt")).toString();
		s.endGroup();
		return ts;
	}

	void save() const
	{
		QSettings s;
		s.beginGroup(QStringLiteral("tutor"));
		s.setValue(QStringLiteral("advisor_engine"), advisorEngineName);
		s.setValue(QStringLiteral("multi_pv"), multiPv);
		s.setValue(QStringLiteral("search_depth"), searchDepth);
		s.setValue(QStringLiteral("move_time_ms"), moveTimeMs);
		s.setValue(QStringLiteral("advisor_threads"), advisorThreads);

		s.setValue(QStringLiteral("llm_provider"), llmProvider);
		s.setValue(QStringLiteral("ollama_url"), ollamaUrl.trimmed());
		s.setValue(QStringLiteral("ollama_model"), ollamaModel.trimmed());
		s.setValue(QStringLiteral("gemini_api_key"), geminiApiKey.trimmed());
		s.setValue(QStringLiteral("gemini_model"), geminiModel.trimmed());
		s.setValue(QStringLiteral("claude_api_key"), claudeApiKey.trimmed());
		s.setValue(QStringLiteral("claude_model"), claudeModel.trimmed());
		s.setValue(QStringLiteral("thinking_mode"), thinkingMode);
		s.setValue(QStringLiteral("temperature"), temperature);

		s.setValue(QStringLiteral("auto_analyze"), autoAnalyze);
		s.setValue(QStringLiteral("show_hint_arrows"), showHintArrows);
		s.setValue(QStringLiteral("skill_level"), skillLevel);
		s.setValue(QStringLiteral("custom_system_prompt"), customSystemPrompt.trimmed());
		s.endGroup();
	}
};

/*!
 * \brief Clamps the advisor engine's move time so it stays strictly shorter
 *        than the human player's remaining clock.
 *
 * Always reserves at least \c kMinHumanReserveMs (2000 ms) or 50% of the
 * human's remaining time, whichever leaves the human more time to decide and move.
 * Returns -1 when too little time remains to run the advisor safely.
 */
inline int clampAdvisorMoveTimeMs(int configuredMoveTimeMs,
				  int humanRemainingMs,
				  bool humanIsInfinite)
{
	constexpr int kMinHumanReserveMs = 2000;
	constexpr int kMinAdvisorTimeMs = 250;

	if (humanIsInfinite)
		return configuredMoveTimeMs;

	if (humanRemainingMs <= kMinHumanReserveMs)
		return -1;

	const int maxAllowedMs = qMin(humanRemainingMs - kMinHumanReserveMs,
				      humanRemainingMs / 2);
	if (maxAllowedMs < kMinAdvisorTimeMs)
		return -1;

	if (configuredMoveTimeMs <= 0)
		return maxAllowedMs;

	return qMin(configuredMoveTimeMs, maxAllowedMs);
}

/*!
 * \brief Per-game Human Augmented (HA) configuration attached to a game tab.
 */
struct HaGameConfig
{
	bool enabled[2] = { false, false };
	EngineConfiguration advisorConfig[2];

	bool isAnyEnabled() const
	{
		return enabled[0] || enabled[1];
	}
};

#endif // TUTORTYPES_H
