# Projects

2 January 2027.

**Save project** writes one small file, `PHOTO.darkroom.json`, with everything about the work on a photograph: the settings of the print on screen, every locked negative with the print last made from it, and the print kept to compare with.

- **The photograph is not inside.** It stays where it is, as the specification asks, and is recognised by its SHA-256 hash, so it can be renamed or moved. The project names it, to help find it.
- **Open saved** opens projects, recipes and pictures with a recipe inside, before or after the photo. In a fresh browser the prints come back the same to the last pixel; a test checks this.
- Opened over other work on the same photo, a project adds its locked negatives to those already there. None are replaced, and a number that is taken gets the next free one.
- Every recipe in the file is checked by the engine before anything changes.
- The file holds hashes of the film and paper profiles. If these or the engine have changed since, the app says that prints will not match exactly.
- The app asks before closing the page or opening another photo would lose locked negatives that are not saved.

Limits: undo steps are not saved. Nothing is saved by itself. The profiles themselves are not in the file, so an old project is printed with the current ones.
