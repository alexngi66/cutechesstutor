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

#ifndef TUTORWIDGET_H
#define TUTORWIDGET_H

#include <QList>
#include <QString>
#include <QWidget>
#include "tutor/tutortypes.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTextBrowser;

/*!
 * \brief Dockable UI panel for Human Augmented (HA) mode.
 *
 * Displays top candidate moves proposed by the advisor engine (with one-click
 * "Play" buttons alongside free board movement), streamed LLM commentary,
 * and an interactive follow-up chat input.
 */
class TutorWidget : public QWidget
{
	Q_OBJECT

	public:
		explicit TutorWidget(QWidget* parent = nullptr);

		bool autoAnalyzeEnabled() const;
		bool showArrowsEnabled() const;
		QString thinkingMode() const;
		void setAutoAnalyzeEnabled(bool enabled);
		void setShowArrowsEnabled(bool enabled);
		void setThinkingMode(const QString& mode);

		void setStatus(const QString& text, bool isError = false);
		void setPendingPlaceholder(const QString& text);
		void setCandidates(const QList<TutorCandidate>& candidates);
		void clearCandidates();
		void setCanPlayCandidate(bool canPlay);
		void setStreaming(bool streaming);

		void resetTranscript(const QString& headerTitle, const QString& openingLine = QString());
		void beginAssistantMessage(const QString& label);
		void appendAssistantDelta(const QString& deltaMarkdown);
		void finishAssistantMessage();
		void appendUserMessage(const QString& text);
		void appendSystemNotice(const QString& text, bool isError = false);

		QString latestCommentary() const;

	signals:
		void analyzeRequested();
		void stopRequested();
		void autoAnalyzeToggled(bool enabled);
		void showArrowsToggled(bool enabled);
		void thinkingModeChanged(const QString& mode);
		void saveCommentRequested();
		void candidateSelected(int rank);
		void playCandidateRequested(int index);
		void chatQuestionSubmitted(const QString& question);

	private slots:
		void onSendClicked();
		void onTableCellClicked(int row, int column);
		void onTableCellDoubleClicked(int row, int column);

	private:
		struct ChatEntry
		{
			QString kind;    // "header", "user", "assistant", "notice", "error"
			QString label;
			QString content; // raw text or markdown
		};

		void rebuildTranscript();
		void updatePlayButtonsEnabled();
		static QString candidateColorHex(int rank);

		QLabel* m_statusLabel;
		QPushButton* m_analyzeBtn;
		QCheckBox* m_autoCheck;
		QCheckBox* m_arrowsCheck;
		QComboBox* m_thinkingCombo;
		QPushButton* m_saveCommentBtn;

		QTableWidget* m_candidatesTable;
		QList<QPushButton*> m_playButtons;
		QList<TutorCandidate> m_candidates;
		bool m_canPlayCandidate;

		QTextBrowser* m_transcript;
		QList<ChatEntry> m_entries;
		QString m_latestCommentary;
		QString m_pendingPlaceholder;

		QLineEdit* m_chatInput;
		QPushButton* m_sendBtn;
		QPushButton* m_stopBtn;
};

#endif // TUTORWIDGET_H
