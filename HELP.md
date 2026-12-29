# ForgeStudio help

ForgeStudio lets a language model read and edit files in one folder you choose. By default the
model runs on your own computer, and the internet is used only to download `llama.cpp` and the
model. You can switch to an online model, which is faster and usually more capable.

## Install
These steps are for Linux; for Windows and macOS see README.md.

Download the `.deb`, then double-click it, or run:

    sudo apt install ./forgestudio_*.deb

Ubuntu 22.04 and Linux Mint 21 or newer, on a 64-bit Intel or AMD computer.

## Quick start
1. Open **ForgeStudio** from the menu. It scans your computer and downloads `llama.cpp`.
2. Pick one of the models offered and press **Download**. They are several gigabytes. If the
   download is interrupted, start the app again and press Download: it continues where it stopped.
3. When the top line says the model is running, press **Choose folder…** and pick a project
   folder. Your home folder cannot be chosen.
4. Type a request and press **Send** (or Ctrl+Enter).

![The main window](help/window.png)

The menu bar has **File** (open folder, new conversation, exit), **Settings** (Ctrl+,),
**Theme** (the same as your desktop, light or dark) and **Help** (F1, this guide).

## Settings
Open **Settings > Preferences…**.

**Models** opens the list of local models, or the choice between local and online.

**Connections** shows whether Blender and VS Code were found. ForgeStudio looks for copies installed from your software store, Flatpak, Snap, a `.deb`, or
unpacked from a download. Open the list to choose between them. Press **Test** to check that one
works. For Blender this creates a small test file in the background, and shows Blender's own
message if it cannot. If it says **Not found**, press **Browse…** and choose the program file.
Flatpak and Snap copies cannot be sandboxed by ForgeStudio; each command says so before it runs.
Press **OK** to keep your choices.

![The Connections tab](help/connections.png)

## Approving a change
The model shows each file change before it makes it. Read it, then press **Approve change** or
**Reject**.

![Approving a file change](help/review.png)

## Choosing another model
Press **Models… > Download another…**, then **Browse Hugging Face…**. Search, pick a model on
the left, then a file on the right. The list says whether each file fits your computer and marks
one as recommended. Smaller files download and answer faster but make more mistakes. Files whose
names contain `Q4_K_M` are a good balance. Not every model can use tools; ForgeStudio warns you
when one probably cannot. Models that need a Hugging Face account, and models split into several
files, are not supported.

![Browsing Hugging Face](help/hub.png)

## Faster answers on your own computer
A model running on the CPU takes a while to read ForgeStudio's instructions and tool
descriptions before it answers. Once you choose a folder, it reads them ahead: the line above the
message box says **Getting the model ready**. For questions that need no files, tick **Quick
chat**, which leaves the tools out. A smaller model is faster too.

## Online models
Press **Local / Online…**, choose **Online model**, pick a provider, paste your API key, press
**Load list**, pick a model and press **OK**.

![Choosing an online model](help/online.png)

| Provider | Get a key at | Cost |
|---|---|---|
| OpenRouter | openrouter.ai/keys | Models ending in `:free` cost nothing, with a daily limit |
| Google Gemini | aistudio.google.com | Has a free tier; Google may use and review what you send on it |
| OpenAI | platform.openai.com | Paid |
| Anthropic | platform.claude.com | Paid |

Limits and prices change; check the provider's site. **Other** takes any OpenAI-compatible
address, including a server on this computer such as Jan (`http://127.0.0.1:1337/v1`).

While online, what you type and **any file the model reads** are sent to the provider, including
passwords or keys stored in those files. Choose a folder accordingly. Your API key is saved in
`~/.local/share/forgestudio/online.json`, readable only by your user account.

## Changes to files
The model may read any file in the chosen folder without asking. It can only change a file after
you press **Approve change** on the diff. Lines starting with `-` are removed and `+` are added.
Codes such as `<U+202E>` are invisible characters; reject the change if you did not expect them.

Models make mistakes. Keep a copy, or use Git, for anything you care about.

## Building, Blender and VS Code
Tick **Let the model run builds, Blender and VS Code**. It is off each time you start the app.
Every command is shown, with any script it runs, and nothing happens until you press **Run it**.
Blender and builds run in the background: no window opens.

![Approving a command](help/command.png)

**Open in VS Code** opens your project folder. **Open in Blender** opens the newest `.blend`
file in that folder. Only these buttons open a window.

| Tool | What the model can do | Install if missing |
|---|---|---|
| Build | CMake configure/build/test, make, dotnet, npm, Python run/test | `sudo apt install cmake g++` (or `nodejs npm`, `dotnet8`) |
| Blender | Run a script it wrote, render a PNG, export glb, fbx, obj or stl | `sudo apt install blender python3-numpy` |
| VS Code | Install a few common extensions | VS Code from code.visualstudio.com |

With `bubblewrap` installed, commands can write only in your project folder and package caches,
and cannot see your SSH keys or ForgeStudio's API key. They can still read your other files and
use the network, so the sandbox limits damage but is not a guarantee. On some systems (for example Ubuntu 24.04) the sandbox is not allowed to start;
the approval screen then says **NOT SANDBOXED**. VS Code is never sandboxed.

A build runs whatever the project's build files say. Read the diffs of those files before
approving, and do not build a project you do not trust.

Renders use Cycles on the processor, so they can be slow. Each created file is listed in
`assets.json`. Commands are stopped after 10 minutes.

Try: "Write hello.cpp and a CMakeLists.txt, then configure and build it." or "Write a Blender
script that makes a red cube with a camera and a light and saves cube.blend. Run it, then render
cube.png."

## Live Blender (MCP)

Optional. The model works in the Blender you have open, through Blender's own MCP add-on. Without
it, ForgeStudio runs Blender in the background as before.

1. Use Blender 5.1 or newer, and install and start the MCP add-on (the same one Claude Desktop uses).
2. Install [uv](https://docs.astral.sh/uv/) and download the server:
   `git clone https://projects.blender.org/lab/blender_mcp.git`
3. In **Settings > Connections**, under **Live Blender (MCP)**, press **Server folder…** and choose
   the `blender_mcp` folder.
4. Press **Test** with Blender open, then **OK**.
5. In the chat, tick **Let the model run builds, Blender and VS Code**. Quick chat must be off.

Code the model wants to run is shown first for you to approve. It runs inside your Blender with
no sandbox, so save your work before you start. A local model is given only three of the tools,
to leave room for your question; an online model gets them all. Pictures Blender returns are shown
to you, but the model cannot see them.

## Buttons
The line above the message box shows what the model is doing and for how long.

- **Stop** ends the current answer.
- **New conversation** makes the model forget what was said. Use it when a conversation gets long.
- **Stop model** frees the memory the model uses.
- **Models…** switches, downloads or deletes models.

## What to try
- "What files are in this folder?"
- "Read notes.txt and summarise it."
- "Create hello.py that prints today's date."
- "In hello.py, change the message to say good morning."

## Limits
- Without a separate graphics card the model runs on the processor. Answers can take minutes.
- Files over 1 MB cannot be read, and the model sees large files a piece at a time.
- One request is limited to 16 steps. Ask for smaller pieces of work.
- The model cannot run arbitrary terminal commands.
- Searching a very large folder can pause the window for a moment.

## Problems
| What you see | What to do |
|---|---|
| Port 9931 is already in use | Close the other ForgeStudio, or the program using that port. |
| The model server stopped | Close other programs to free memory, or pick a smaller model in **Models…**. |
| No listed model fits | Free disk space, or use a computer with more memory. |
| The answer is cut off or confused | Press **New conversation** and ask for less. |

The model server's log is `~/.local/share/forgestudio/logs/llama-server.log`.

## Terminal commands
    forgestudio --scan                 show the detected hardware
    forgestudio --list-models          list the models that fit
    forgestudio --check-server         load the model and ask one question
    forgestudio --help                 all options

## Update and remove
Install a newer `.deb` over the old one; models are kept. To remove the app:

    sudo apt remove forgestudio

Models and settings stay in `~/.local/share/forgestudio`. Delete that folder to free the space.
