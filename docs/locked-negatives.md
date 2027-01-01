# Locked negatives

1 January 2027.

**Lock this negative**, in the Develop section, keeps the negative on screen. Nothing changes it afterwards.

- Film controls stay usable. Changing the light, film, exposure, development or camera-file settings starts a new negative, as the specification asks, and the locked one stays in a list. Lock as many as you like.
- Click a locked negative to print from it again. It comes back with the print settings last used on it, as a thin negative and a dense one need different printing. "Show as" stays as it is.
- Going back is one step for Undo. Locking and unlocking are not steps, and Undo never removes a locked negative.
- Unlocking only takes the negative off the list. The print stays on screen.

A negative is stored as its settings and not as pixels. The engine gives the same negative for the same settings, and a test checks that the negative, the print and every pixel's hash are the same after going back.

**Save project** keeps the whole list in a file, see `projects.md`. The app asks before unsaved locked negatives would be lost, when another photo is opened or the page is closed.
