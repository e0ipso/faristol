<!-- Draft comment for GitHub issue #11. Not posted. -->

Thank you for the report. I tried to reproduce it, and I could not.

I tested the same steps with Joplin Desktop 3.7.24, a new Joplin profile and a new File system sync folder. Joplin first made a parent notebook and synced. In Faristol, I created a child notebook under that parent, then a note with a title and two paragraphs in the new notebook. After one Joplin sync, Joplin showed the new notebook under its parent, and the note with its title and body. The Joplin log had no errors for the new items.

I ran this with two builds, and both worked:

- a dev build of the current code
- the Flatpak bundle, which opened the folder through the desktop portal

The v0.1.0, v0.1.1 and v0.2.0 releases use the same code to create notebooks and notes.

So I need some details about your setup. Please answer what you can:

1. Which Faristol build do you use: the Flatpak, the `.deb` or `.rpm` package, or a build from source? Which version?
2. Which sync folder does Faristol show? Open **Configure Faristol** (**Ctrl+Shift+,**) and look at **Sync folder**. Hover over the path to see all of it. With the Flatpak, the path can start with `/run/user/<id>/doc/`.
3. Which Joplin Desktop version do you use (**Help › About Joplin**)? Which sync target is set, and which directory is in `sync.2.path` (**Tools › Options › Synchronisation**)? Is it the same folder that you chose in Faristol?
4. Does another tool copy or sync that folder between computers, for example Syncthing, Nextcloud or Dropbox? Did Faristol and Joplin run on the same computer?
5. Did a Joplin sync finish after you made the notebook and the note? What did Joplin show at the end of the sync?
6. Can you send the lines of Joplin's `log.txt` that mention the new notebook or note? The file is in the Joplin profile directory (**Help › Open profile directory**). Lines with `createLocal`, `On file` or `Missing required property` help most. Please remove anything private first.
7. Faristol makes a new notebook inside the notebook that you opened. Did you look for it under that parent notebook in Joplin, with the parent expanded? Is the note in **All notes**?
8. What did Faristol show after each step? For example, "Notebook created" after you made the notebook, and "Saved" after you saved the note. Did you see an error?
9. When you close and open Faristol again, does it still show the new notebook and the note?

Thanks again. With these details I can find where the items get lost.
