# Key map profiles

Ready-made starting points for iDeskRemote's key mapping. Import one from the app
(**Profile > Import a profile…**), then open the editor (`F2`) and drag every control onto its
real place: games, phones and personal layouts all differ, so the positions here are only a
first guess.

| File | For | Notes |
|---|---|---|
| `shooter.txt` | PUBG Mobile, Free Fire and similar | WASD, mouse look, fire that steers the aim, scope with lower sensitivity, wheel zoom |
| `moba.txt` | Arena of Valor (Liên Quân) and similar | WASD or hold the right button to move, Q/E/R aimed with the cursor, X cancels, Enter chats |
| `racing.txt` | Racing games with on-screen steering | Eased steering on A/D, gamepad stick and triggers |

Each file records the picture shape it was made for (`aspect`). On a phone or tablet with a
different shape the app refits it, keeping every control's distance from its screen edge.

## Contributing a profile

1. Arrange it in the editor on the real game and check it in play.
2. Export it (**Profile > Export this profile…**).
3. Add a comment at the top: the game, the game's own layout preset if it has several, and the
   device you made it on.
4. Open a pull request adding the file here and a row to the table above.

The file format is described in [docs/KEYMAP.md](../docs/KEYMAP.md).
