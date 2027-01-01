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

#ifndef TUTORPROMPTBUILDER_H
#define TUTORPROMPTBUILDER_H

#include <QList>
#include <QString>
#include <QVector>
#include <board/side.h>
#include <pgngame.h>
#include "tutor/tutortypes.h"

/*!
 * \brief Builds engine-grounded prompts and detects ECO openings for the LLM coach.
 */
class TutorPromptBuilder
{
	public:
		static QString detectOpening(const QVector<PgnGame::MoveData>& history);
		static QString detectOpeningAfterMove(const QVector<PgnGame::MoveData>& history,
						      const QString& sanMove);
		static QString formatPgnMoves(const QVector<PgnGame::MoveData>& history,
					      int maxPlies = 40);

		static QString buildSystemPrompt(const QString& skillLevel,
						 const QString& customPrompt = QString());
		static QString buildInitialUserPrompt(const QString& fen,
						      Chess::Side sideToMove,
						      const QVector<PgnGame::MoveData>& history,
						      const QString& currentOpening,
						      const QList<TutorCandidate>& candidates);
};

#endif // TUTORPROMPTBUILDER_H
