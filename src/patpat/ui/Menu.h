#pragma once

class IClientInstance;

namespace patpat::ui {

// PatPat's own settings menu, drawn over the game like Lamium's.
// Returns false if it couldn't open.
bool openMenu(IClientInstance& client);
bool isMenuOpen();

void installMenu();
void removeMenu();

} // namespace patpat::ui
