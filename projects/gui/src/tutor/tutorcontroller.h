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

#ifndef TUTORCONTROLLER_H
#define TUTORCONTROLLER_H

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVector>
#include <board/genericmove.h>
#include <board/result.h>
#include <pgngame.h>
#include "tutor/tutortypes.h"

namespace Chess {
	class Board;
}
class QTimer;
class ChessGame;
class ChessPlayer;
class GameViewer;
class TutorEngine;
class LlmClient;
class TutorWidget;

/*!
 * \brief Coordinates the Human Augmented (HA) advisor engine, LLM client,
 *        TutorWidget UI, and BoardScene hint arrows for the active game tab.
 *
 * Lives entirely on the GUI thread. Maintains its own shadow Chess::Board and
 * move history mirror updated via queued signals from ChessGame so it never
 * accesses worker-thread objects directly without synchronization.
 */
class TutorController : public QObject
{
	Q_OBJECT

	public:
		explicit TutorController(TutorWidget* widget, QObject* parent = nullptr);
		virtual ~TutorController();

		void attachGame(ChessGame* game,
				PgnGame* pgn,
				const HaGameConfig& haConfig,
				GameViewer* viewer);
		void detachGame();
		void onSettingsChanged();
		void shutdown();

	signals:
		void saveCommentRequested(const QString& commentary);
		void debugMessage(const QString& line);

	private slots:
		void onGameMoveMade(const Chess::GenericMove& move,
				    const QString& sanString,
				    const QString& comment);
		void onGameFenChanged(const QString& fenString);
		void onGameStarted(ChessGame* game);
		void onGameFinished(ChessGame* game, Chess::Result result);
		void onPlayerStartedThinking(int sideIndex, int timeLeftMs);
		void onLlmElapsedTick();

		void onAnalyzeRequested();
		void onStopRequested();
		void onAutoAnalyzeToggled(bool enabled);
		void onShowArrowsToggled(bool enabled);
		void onThinkingModeChanged(const QString& mode);
		void onSaveCommentClicked();
		void onCandidateSelected(int rank);
		void onPlayCandidateRequested(int index);
		void onChatQuestionSubmitted(const QString& question);

		void onCandidatesUpdated(int requestId, const QList<TutorCandidate>& candidates);
		void onAnalysisFinished(int requestId, const QList<TutorCandidate>& candidates);
		void onEngineError(const QString& message);

		void onLlmChunk(int requestId, const QString& deltaText);
		void onLlmThinkingActivity(int requestId);
		void onLlmFinished(int requestId, const QString& fullText);
		void onLlmError(int requestId, const QString& errorMessage);

	private:
		void cancelCurrentWork();
		void syncShadowBoardFromPgn(PgnGame* pgn);
		void updateTurnState(bool allowAutoAnalyze);
		bool isHaTurn() const;
		bool canHumanMoveNow() const;
		int currentRemainingMs(Chess::Side side, bool& isInfinite) const;
		bool queryHumanTimeBudget(int configuredMoveTimeMs,
					  int& effectiveMoveTimeMs,
					  bool& wasClamped) const;
		bool ensureEngineStarted(QString* errorOut);
		EngineConfiguration resolveAdvisorConfig() const;
		void updateBoardArrows();
		void startCommentaryForCandidates(const QList<TutorCandidate>& candidates);
		void startLlmWaitTimer(const QString& statusLabel, const QString& placeholderText);
		void stopLlmWaitTimer();
		QString pendingPlaceholderForMode(const QString& mode, qint64 elapsedSecs = -1) const;
		QString currentPositionHeader() const;

		TutorWidget* m_widget;
		TutorEngine* m_engine;
		LlmClient* m_llm;

		QPointer<ChessGame> m_game;
		QPointer<ChessPlayer> m_trackedPlayers[2];
		QPointer<GameViewer> m_viewer;
		HaGameConfig m_haConfig;
		bool m_timeControlInfinite[2];
		int m_lastKnownTimeMs[2];
		bool m_clockEverStarted[2];
		QString m_variant;
		Chess::Board* m_shadowBoard;
		QVector<PgnGame::MoveData> m_history;
		bool m_gameFinished;

		QList<TutorCandidate> m_candidates;
		QList<LlmMessage> m_conversation;
		int m_activeLlmRequestId;
		int m_selectedRank;
		bool m_awaitingCommentary;
		bool m_llmGotFirstChunk;
		QString m_llmWaitLabel;
		QString m_llmWaitMode;
		bool m_sawThinkingActivity;
		QTimer* m_llmElapsedTimer;
		QElapsedTimer m_llmElapsed;
};

#endif // TUTORCONTROLLER_H
