/*
    This file is part of Cute Chess.
    Copyright (C) 2008-2018 Cute Chess authors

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

#include "newgamedlg.h"
#include "ui_newgamedlg.h"

#include <QAbstractItemView>
#include <QSettings>

#include <board/boardfactory.h>
#include <chessgame.h>
#include <enginebuilder.h>
#include <humanbuilder.h>
#include <enginemanager.h>
#include <openingsuite.h>

#include "cutechessapp.h"
#include "engineconfigurationmodel.h"
#include "engineconfigproxymodel.h"
#include "engineconfigurationdlg.h"
#include "stringvalidator.h"

#if 0
#include <modeltest.h>
#endif

NewGameDialog::NewGameDialog(EngineManager* engineManager, QWidget* parent)
	: QDialog(parent),
	  m_engineManager(engineManager),
	  ui(new Ui::NewGameDialog)
{
	Q_ASSERT(engineManager != nullptr);
	ui->setupUi(this);
	ui->m_gameSettings->enableSplitTimeControls(true);

	m_engines = new EngineConfigurationModel(m_engineManager, this);
	#if 0
	new ModelTest(m_engines, this);
	#endif

	connect(ui->m_configureWhiteEngineButton, SIGNAL(clicked()),
		this, SLOT(configureEngine()));
	connect(ui->m_configureBlackEngineButton, SIGNAL(clicked()),
		this, SLOT(configureEngine()));

	m_proxyModel = new EngineConfigurationProxyModel(this);
	m_proxyModel->setSourceModel(m_engines);
	m_proxyModel->setSortCaseSensitivity(Qt::CaseInsensitive);
	m_proxyModel->sort(0);
	m_proxyModel->setDynamicSortFilter(true);

	StringValidator* engineValidator = new StringValidator(this);
	engineValidator->setModel(m_proxyModel);

	connect(ui->m_whiteEngineComboBox, SIGNAL(currentIndexChanged(int)),
		this, SLOT(onEngineChanged(int)));
	connect(ui->m_blackEngineComboBox, SIGNAL(currentIndexChanged(int)),
		this, SLOT(onEngineChanged(int)));

	ui->m_whiteEngineComboBox->setModel(m_proxyModel);
	ui->m_whiteEngineComboBox->setValidator(engineValidator);
	ui->m_blackEngineComboBox->setModel(m_proxyModel);
	ui->m_blackEngineComboBox->setValidator(engineValidator);

	connect(ui->m_gameSettings, SIGNAL(variantChanged(QString)),
		this, SLOT(onVariantChanged(QString)));
	onVariantChanged(ui->m_gameSettings->chessVariant());

	connect(ui->m_whitePlayerHumanRadio, &QRadioButton::toggled, this, [=](bool checked)
	{
		if (checked)
			setPlayerType(Chess::Side::White, Human);
	});
	connect(ui->m_whitePlayerHaRadio, &QRadioButton::toggled, this, [=](bool checked)
	{
		if (checked)
			setPlayerType(Chess::Side::White, HumanAugmented);
	});
	connect(ui->m_whitePlayerCpuRadio, &QRadioButton::toggled, this, [=](bool checked)
	{
		if (checked)
			setPlayerType(Chess::Side::White, CPU);
	});
	connect(ui->m_blackPlayerHumanRadio, &QRadioButton::toggled, this, [=](bool checked)
	{
		if (checked)
			setPlayerType(Chess::Side::Black, Human);
	});
	connect(ui->m_blackPlayerHaRadio, &QRadioButton::toggled, this, [=](bool checked)
	{
		if (checked)
			setPlayerType(Chess::Side::Black, HumanAugmented);
	});
	connect(ui->m_blackPlayerCpuRadio, &QRadioButton::toggled, this, [=](bool checked)
	{
		if (checked)
			setPlayerType(Chess::Side::Black, CPU);
	});

	connect(ui->m_gameSettings, &GameSettingsWidget::statusChanged, [=](bool ok)
	{
		ui->m_buttonBox->button(QDialogButtonBox::Ok)->setEnabled(ok);
	});

	readSettings();
}

NewGameDialog::~NewGameDialog()
{
	delete ui;
}

void NewGameDialog::accept()
{
	writeSettings();
	QDialog::accept();
}

void NewGameDialog::readSettings()
{
	QSettings s;
	s.beginGroup(QStringLiteral("games/new_game"));

	auto restoreSide = [&](Chess::Side side,
			       const QString& engineKey,
			       const QString& typeKey,
			       QComboBox* combo,
			       QRadioButton* humanRadio,
			       QRadioButton* haRadio,
			       QRadioButton* cpuRadio) {
		const QString savedEngine = s.value(engineKey).toString();
		if (!savedEngine.isEmpty())
		{
			const int idx = combo->findText(savedEngine);
			if (idx >= 0)
			{
				combo->setCurrentIndex(idx);
				onEngineChanged(idx, side);
			}
		}
		else if (combo->currentIndex() >= 0)
		{
			onEngineChanged(combo->currentIndex(), side);
		}

		const QString savedType = s.value(typeKey, QStringLiteral("human")).toString();
		if (savedType == QLatin1String("ha") && haRadio->isEnabled())
			haRadio->setChecked(true);
		else if (savedType == QLatin1String("cpu") && cpuRadio->isEnabled())
			cpuRadio->setChecked(true);
		else
			humanRadio->setChecked(true);
	};

	restoreSide(Chess::Side::White,
		    QStringLiteral("white_engine"),
		    QStringLiteral("white_player_type"),
		    ui->m_whiteEngineComboBox,
		    ui->m_whitePlayerHumanRadio,
		    ui->m_whitePlayerHaRadio,
		    ui->m_whitePlayerCpuRadio);

	restoreSide(Chess::Side::Black,
		    QStringLiteral("black_engine"),
		    QStringLiteral("black_player_type"),
		    ui->m_blackEngineComboBox,
		    ui->m_blackPlayerHumanRadio,
		    ui->m_blackPlayerHaRadio,
		    ui->m_blackPlayerCpuRadio);

	s.endGroup();
}

void NewGameDialog::writeSettings() const
{
	auto typeToString = [](PlayerType type) -> QString {
		switch (type)
		{
		case HumanAugmented: return QStringLiteral("ha");
		case CPU:            return QStringLiteral("cpu");
		default:             return QStringLiteral("human");
		}
	};

	QSettings s;
	s.beginGroup(QStringLiteral("games"));
	ui->m_gameSettings->timeControl(Chess::Side::White).writeSettings(&s);

	s.beginGroup(QStringLiteral("second_time_control"));
	ui->m_gameSettings->timeControl(Chess::Side::Black).writeSettings(&s);
	s.endGroup(); // "second_time_control"

	s.beginGroup(QStringLiteral("new_game"));
	s.setValue(QStringLiteral("white_player_type"), typeToString(playerType(Chess::Side::White)));
	s.setValue(QStringLiteral("black_player_type"), typeToString(playerType(Chess::Side::Black)));
	s.setValue(QStringLiteral("white_engine"), ui->m_whiteEngineComboBox->currentText());
	s.setValue(QStringLiteral("black_engine"), ui->m_blackEngineComboBox->currentText());
	s.endGroup(); // "new_game"

	s.endGroup(); // "games"
}

ChessGame* NewGameDialog::createGame() const
{
	bool ok = true;
	const QString variant = ui->m_gameSettings->chessVariant();
	auto board = Chess::BoardFactory::create(variant);
	auto pgn = new PgnGame();
	pgn->setSite(QSettings().value("pgn/site").toString());
	auto game = new ChessGame(board, pgn);

	for (int i = 0; i < 2; i++)
	{
		auto side = Chess::Side::Type(i);
		game->setTimeControl(ui->m_gameSettings->timeControl(side), side);
	}

	game->setAdjudicator(ui->m_gameSettings->adjudicator());

	auto suite = ui->m_gameSettings->openingSuite();
	if (suite)
	{
		int depth = ui->m_gameSettings->openingSuiteDepth();
		ok = game->setMoves(suite->nextGame(depth));
		delete suite;
	}

	auto book = ui->m_gameSettings->openingBook();
	if (book)
	{
		int depth = ui->m_gameSettings->bookDepth();
		game->setBookOwnership(true);

		for (int i = 0; i < 2; i++)
		{
			auto side = Chess::Side::Type(i);
			if (playerType(side) == CPU)
				game->setOpeningBook(book, side, depth);
		}
	}

	if (!ok)
	{
		delete game;
		return nullptr;
	}

	return game;
}

PlayerBuilder* NewGameDialog::createPlayerBuilder(Chess::Side side) const
{
	if (playerType(side) == CPU)
	{
		auto config = m_engineConfig[side];
		ui->m_gameSettings->applyEngineConfiguration(&config);

		return new EngineBuilder(config);
	}
	bool ignoreFlag = QSettings().value("games/human_can_play_after_timeout",
					   true).toBool();
	QString playerName = CuteChessApplication::userName();
	if (playerType(side) == HumanAugmented)
		playerName += tr(" (HA)");
	return new HumanBuilder(playerName, ignoreFlag);
}

bool NewGameDialog::isHumanAugmented(Chess::Side side) const
{
	return playerType(side) == HumanAugmented;
}

HaGameConfig NewGameDialog::haGameConfig() const
{
	HaGameConfig cfg;
	for (int i = 0; i < 2; ++i)
	{
		auto side = Chess::Side::Type(i);
		if (playerType(side) == HumanAugmented)
		{
			cfg.enabled[i] = true;
			cfg.advisorConfig[i] = m_engineConfig[i];
		}
	}
	return cfg;
}

void NewGameDialog::setPlayerType(Chess::Side side, PlayerType type)
{
	const bool needsEngine = (type == CPU || type == HumanAugmented);
	if (side == Chess::Side::White)
	{
		ui->m_whiteEngineComboBox->setEnabled(needsEngine);
		ui->m_configureWhiteEngineButton->setEnabled(needsEngine);
	}
	else
	{
		ui->m_blackEngineComboBox->setEnabled(needsEngine);
		ui->m_configureBlackEngineButton->setEnabled(needsEngine);
	}

	int humanCount = 0;
	if (playerType(Chess::Side::White) != CPU)
		humanCount++;
	if (playerType(Chess::Side::Black) != CPU)
		humanCount++;
	ui->m_gameSettings->onHumanCountChanged(humanCount);
}

NewGameDialog::PlayerType NewGameDialog::playerType(Chess::Side side) const
{
	Q_ASSERT(!side.isNull());

	if (side == Chess::Side::White)
	{
		if (ui->m_whitePlayerCpuRadio->isChecked())
			return CPU;
		if (ui->m_whitePlayerHaRadio->isChecked())
			return HumanAugmented;
		return Human;
	}
	else
	{
		if (ui->m_blackPlayerCpuRadio->isChecked())
			return CPU;
		if (ui->m_blackPlayerHaRadio->isChecked())
			return HumanAugmented;
		return Human;
	}
}

void NewGameDialog::configureEngine()
{
	Chess::Side side;
	if (QObject::sender() == ui->m_configureWhiteEngineButton)
		side = Chess::Side::White;
	else
		side = Chess::Side::Black;

	EngineConfigurationDialog dlg(EngineConfigurationDialog::ConfigureEngine, this);
	dlg.applyEngineInformation(m_engineConfig[side]);

	if (dlg.exec() == QDialog::Accepted)
		m_engineConfig[side] = dlg.engineConfiguration();
}

void NewGameDialog::onVariantChanged(const QString& variant)
{
	m_proxyModel->setFilterVariant(variant);

	bool empty = m_proxyModel->rowCount() == 0;
	if (empty)
	{
		ui->m_whitePlayerHumanRadio->setChecked(true);
		ui->m_blackPlayerHumanRadio->setChecked(true);
	}

	ui->m_whitePlayerCpuRadio->setDisabled(empty);
	ui->m_blackPlayerCpuRadio->setDisabled(empty);
	ui->m_whitePlayerHaRadio->setDisabled(empty);
	ui->m_blackPlayerHaRadio->setDisabled(empty);
}

void NewGameDialog::onEngineChanged(int index, Chess::Side side)
{
	if (side == Chess::Side::NoSide)
	{
		if (QObject::sender() == ui->m_whiteEngineComboBox)
			side = Chess::Side::White;
		else
			side = Chess::Side::Black;
	}

	auto modelIndex = m_proxyModel->index(index, 0);
	if (modelIndex.isValid())
	{
		int i = m_proxyModel->mapToSource(modelIndex).row();
		m_engineConfig[side] = m_engineManager->engineAt(i);
	}
}
