# HydrogenDeco

Use the **Hydrogen** button at the top of the level editor to decorate a slice or a whole layout with your own OpenAI-compatible model.

1. Work on a copy of the level. In **Settings**, enter a base URL, a model ID, and a token if needed. Test the connection, then save.
2. Choose a theme, quality and scope. Start with **Low** and **Current Slice**. Persistent mode needs a vision model.
3. Press **Generate**. Close the panel to inspect the level. Reopen it for progress, pause, resume, stop or review.
4. **Accept** keeps the result. Save the level normally in GD. **Undo AI Deco** removes this run while its objects and channels remain unmodified.

## Data and safety

The configured provider receives your prompt, layout geometry and song timing information. Persistent mode also sends editor render images. Provider fees may apply. Use HTTPS for remote endpoints. The masked token is stored in local Geode saves, without encryption.

Only approved decoration and color trigger IDs are supported. New objects use editor layer 10, with a separate group and isolated colors per slice. Keep layer 10 unlocked. Do not manually edit generated objects, channels or rollback groups before review. There is no offline decoration fallback.
