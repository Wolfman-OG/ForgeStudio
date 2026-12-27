# ForgeStudio help

ForgeStudio lets a language model read and edit files in one folder you choose. By default the
model runs on your own computer, and the internet is used only to download `llama.cpp` and the
model. You can switch to an online model, which is faster and usually more capable.

## Install
Download the `.deb`, then double-click it, or run:

    sudo apt install ./forgestudio_*.deb

Ubuntu 22.04 and Linux Mint 21 or newer, on a 64-bit Intel or AMD computer.

## First start
1. Open **ForgeStudio** from the menu. It scans your computer and downloads `llama.cpp`.
2. Pick one of the models offered and press **Download**. They are several gigabytes. If the
   download is interrupted, start the app again and press Download: it continues where it stopped.
3. When the top line says the model is running, press **Choose folder…** and pick a project
   folder. Your home folder cannot be chosen.
4. Type a request and press **Send** (or Ctrl+Enter).

## Online models
Press **Local / Online…**, choose **Online model**, pick a provider, paste your API key, press
**Load list**, pick a model and press **OK**.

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
- One request is limited to 8 steps. Ask for smaller pieces of work.
- The model cannot run programs or builds.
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
