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

#ifndef TUTORENGINE_H
#define TUTORENGINE_H

#include <QMap>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QVector>
#include <engineconfiguration.h>
#include <pgngame.h>
#include "tutor/tutortypes.h"

namespace Chess {
	class Board;
}

/*!
 * \brief Manages a dedicated second UCI chess engine process for Human Augmented (HA) mode.
 *
 * Completely isolated from GameManager's opponent engine, this class configures MultiPV
 * (typically 3), converts UCI principal variations into SAN, normalizes evaluations to
 * White's point of view, and tags candidate moves with ECO opening names when available.
 */
class TutorEngine : public QObject
{
	Q_OBJECT

	public:
		explicit TutorEngine(QObject* parent = nullptr);
		virtual ~TutorEngine();

		bool start(const EngineConfiguration& config,
			   int multiPv,
			   int threads,
			   QString* error = nullptr);
		void stopEngine();
		bool isRunning() const;
		EngineConfiguration configuration() const;

		void analyzePosition(const QString& fen,
				     const QString& variant,
				     const QVector<PgnGame::MoveData>& history,
				     int depth,
				     int moveTimeMs,
				     int multiPv);
		void cancelAnalysis();

		/*!
		 * Parses a single UCI "info ..." line into \a outCandidate using \a board
		 * (not mutated). Returns true if the line contained a valid PV and score/depth.
		 * Scores are normalized to White's point of view.
		 */
		static bool parseInfoLine(const QString& line,
					  const Chess::Board* board,
					  TutorCandidate& outCandidate);

	signals:
		void candidatesUpdated(int requestId, const QList<TutorCandidate>& candidates);
		void analysisFinished(int requestId, const QList<TutorCandidate>& candidates);
		void errorOccurred(const QString& message);
		void debugMessage(const QString& line);

	private slots:
		void onReadyReadStandardOutput();
		void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
		void onProcessError(QProcess::ProcessError error);

	private:
		enum State
		{
			Stopped,
			Initializing,
			WaitingReady,
			Ready,
			Analyzing,
			Stopping
		};

		struct AnalysisRequest
		{
			bool valid = false;
			int requestId = 0;
			QString fen;
			QString variant;
			QVector<PgnGame::MoveData> history;
			int depth = 16;
			int moveTimeMs = 1500;
			int multiPv = 3;
		};

		void sendLine(const QString& line);
		void handleLine(const QString& line);
		void launchPendingAnalysis();
		void applyOptions(int multiPv, int threads);
		QList<TutorCandidate> sortedCandidates() const;

		QProcess* m_process;
		EngineConfiguration m_config;
		State m_state;
		QByteArray m_readBuffer;

		Chess::Board* m_board;
		int m_currentMultiPv;
		int m_currentThreads;
		int m_nextRequestId;
		int m_activeRequestId;
		QString m_activeVariant;
		QVector<PgnGame::MoveData> m_activeHistory;
		QMap<int, TutorCandidate> m_candidates;
		AnalysisRequest m_pendingRequest;
		bool m_pendingEmitCancelled;
		bool m_stopSent;
		bool m_uciChess960Sent;
};

#endif // TUTORENGINE_H
