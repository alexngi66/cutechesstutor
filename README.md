# Cute Chess Tutor

Cute Chess Tutor (`cutechesstutor`) is a fork of [Cute Chess](https://github.com/cutechess/cutechess)
that adds **Human Augmented (HA)** chess coaching directly inside the desktop GUI.
Play against any native UCI/XBoard engine while a second UCI advisor engine (such as
Stockfish) proposes the top candidate moves and an LLM explains the ideas in real time.

![Cute Chess Tutor — Human Augmented (HA) Mode](docs/images/ha-tutor-screenshot.jpg)

*Human Augmented (HA) mode in action: numbered candidate arrows on the board (#1 green,
#2 blue, #3 amber), the top-3 engine moves table with one-click **Play** buttons, ECO
opening detection (`C42 Petrov's defense`), fast LLM coaching (`2.1s`, `TTFT 1.2s`, `0`
thought tokens with Thinking Mode **Off**), and a follow-up chat box.*

## Human Augmented (HA) Mode

* **Dedicated Second Advisor Engine:** Runs an independent UCI engine instance
  with configurable `MultiPV` (default 3), search depth, move time limit (up to
  120 s), and thread count — isolated from the opponent CPU engine.
* **Clock-Aware HA Time Budgeting:** In timed games, HA automatically clamps its
  advisor search time to stay strictly shorter than your remaining clock (always
  reserving at least 50% or 2 seconds to decide and move, and skipping analysis
  if you drop to ≤ 2 seconds).
* **Multiple LLM Backends:**
  * **Ollama (Local / LAN):** Connects to any reachable Ollama server
    (`/api/chat` with streaming and `/api/tags` **Fetch Models** discovery).
  * **Google Gemini API:** Streams commentary via `streamGenerateContent?alt=sse`
    using the `x-goog-api-key` header (key field or `GEMINI_API_KEY` env var),
    with a **Fetch Models** button to list available `generateContent` models.
    API keys can be created in [Google AI Studio](https://aistudio.google.com/apikey).
    **Note:** Gemini's free tier is **much slower** due to queueing and rate
    limits — for responsive live play, use paid billing or a local/LAN Ollama server.
  * **Anthropic Claude API:** Streams commentary via `/v1/messages` using the
    `x-api-key` header (key field or `ANTHROPIC_API_KEY` env var), with a
    **Fetch Models** button (`/v1/models`) and Extended Thinking mapping.
* **Thinking Mode & Latency Controls:** Switch between **Off** (fastest for live
  play), **Low**, **Medium**, **High**, and **Default** right inside the
  **Tutor (HA)** dock or **Settings**. Displays a live elapsed *Thinking...*
  indicator while waiting, followed by total/TTFT timing and thought-token usage
  (with detailed `[LLM->]` / `[LLM<-]` logs in **View → Engine Debug**).
* **Interactive Coaching UI:**
  * Numbered color-coded candidate arrows (#1 green, #2 blue, #3 amber) that stay
    upright when the board is flipped.
  * One-click **Play** buttons (or double-click a row) to execute a proposed
    move — or ignore the suggestions and drag any piece yourself.
  * Built-in ECO opening detection and 4-ply (2 full moves) candidate lines sent
    to the LLM for crisp, scannable coaching tailored to Beginner, Intermediate,
    or Advanced players.
  * Follow-up **Chat Box** to ask questions about the position, plus **Save to PGN**
    to store coach commentary in move comments.
* **Remembered New Game Defaults:** Accepting **Game → New...** saves your
  White/Black time controls, player types (`Human`, `HA`, `CPU`), and selected
  engines for the next game.

### Quick Start (HA Mode)

1. Launch `./build/cutechesstutor`.
2. Go to **Tools → Settings → Engines** and add a UCI engine (e.g. Stockfish).
3. Go to **Tools → Settings → Tutor (HA)**:
   * Choose your advisor engine, `MultiPV` (3), depth (`0` = no limit if you want
     the full time budget), and time limit per move (e.g. `10000 ms`).
   * Choose **Ollama (Local / LAN)** (set URL and click **Fetch Models**),
     **Google Gemini API** (enter API key or export `GEMINI_API_KEY`, then click
     **Fetch Models**), or **Anthropic Claude API** (enter API key or export
     `ANTHROPIC_API_KEY`, then click **Fetch Models**). Keep in mind that
     Gemini's free tier is much slower than paid billing or a local/LAN Ollama server.
4. Open **Game → New...**, select **Human Augmented (HA)** for your side and
   **CPU** for your opponent (unlock the time-control padlock if using split
   clocks such as 5 min vs. 10 sec), and click **OK**.

## Installation

### Binaries

Upstream Cute Chess binaries are available on the
[Releases](https://github.com/cutechess/cutechess/releases) page (without the
HA tutor additions in this fork).

### Building from source

Cute Chess Tutor requires Qt 6.4 or greater, a compiler with C++17 support and
`cmake`. It depends on the following Qt modules:

* qt-widgets
* qt-svg
* qt-concurrent
* qt-printsupport
* qt-network
* qt-testlib (optional: unit tests)

Run these commands:

    cmake -S . -B build -DWITH_TESTS=ON
    cmake --build build -j4
    ctest --test-dir build --output-on-failure

#### Windows

Every push to `master` (or manual run of the **build cutechesstutor** workflow)
produces a downloadable `cutechesstutor-win64` portable artifact on GitHub Actions
with `Qt6Network.dll` and Schannel TLS bundled via `windeployqt`.

To build locally on Windows (Visual Studio 2022 x64 Developer Command Prompt):

    cmake -S . -B build
    cmake --build build --config Release
    windeployqt --release --no-translations build\Release\cutechesstutor.exe

Documentation is available as plain-text, HTML and Unix manual pages in the
`docs/` directory.

For detailed build instructions for various operating systems, see the
[Building from source](https://github.com/cutechess/cutechess/wiki/Building-from-source)
wiki page.

## Running

The `cutechesstutor` program is the graphical user interface (`./build/cutechesstutor`).
It shares Cute Chess's configuration directory (`~/.config/cutechess/`), so any
engines and settings you already configured carry over automatically.
It can be run either from command-line or from your desktop environment's
application launcher.

The `cutechess-cli` program is the command-line interface for playing
games between chess engines. For example, to play ten games between two Sloppy
engines (assuming `sloppy` is in PATH) with a time control of 40 moves in 60
seconds:

    $ cutechess-cli -engine cmd=sloppy -engine cmd=sloppy -each proto=xboard tc=40/60 -rounds 10

See `cutechess-cli -help` for descriptions of the supported options or manuals
for full documentation.

## License

Cute Chess is released under the GPLv3+ license except for the components in
the `projects/lib/components` and `projects/gui/components` directories which
are released under the MIT License.

## Credits

Cute Chess was written by Ilari Pihlajisto, Arto Jonsson and [contributors](https://github.com/cutechess/cutechess/graphs/contributors)
