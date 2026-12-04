// Athelas - the Saves section: save backups, logs and shader caches.
#include "app.h"
#include "ta_import.h"

std::string logs_dir() { return exe_dir() + "\\Logs"; }   // one folder per play (userdata.h)

static void open_folder(const std::string &d)
{
    SHCreateDirectoryExA(NULL, d.c_str(), NULL);
    if (running_on_wine()) ShellExecuteA(NULL, "open", "winebrowser.exe", ("\"" + d + "\"").c_str(), NULL, SW_SHOWNORMAL);
    else ShellExecuteA(NULL, "open", d.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

static void show_file(const std::string &f) { show_file_in_folder(f); }

// On each game's About page (as COGBox has it): the saves backed up to a zip on the desktop and put back from one,
// the folders, and for the Xbox ports their saved shaders cleared (set aside, not deleted)
void saves_section(App &a, const std::string &game, const std::string &saves, const std::string &shaders, const std::string &gameDir,
                   const std::string &logGame)
{
    section("Folders");
    if (!gameDir.empty()) {
        if (ImGui::Button("Game folder")) ShellExecuteA(NULL, "open", gameDir.c_str(), NULL, NULL, SW_SHOWNORMAL);
        tip(gameDir.c_str());
        ImGui::SameLine();
    }
    std::string where = "Saves: " + (saves.empty() ? std::string("(not found)") : saves);
    // also while a port started outside the launcher runs (a Steam shortcut): its saves may be half written
    bool busy = a.running != NULL || saves.empty() || xbox_port_running();
    if (busy) ImGui::BeginDisabled();
    if (ImGui::Button("Back up saves")) {
        // one walk of the saves, in backup_folder (it was two: folder_has_files first)
        if (GetFileAttributesA(saves.c_str()) == INVALID_FILE_ATTRIBUTES) set_message(a, game + " has no saves yet.", false);
        else {
            std::string zip = backup_name(game), err;
            int n = 0;
            bool empty = false;
            if (backup_folder(saves, zip, n, err, game, &empty)) {
                set_message(a, "Saves backed up (" + std::to_string(n) + (n == 1 ? " file" : " files") + ") to " + std::string(backup_place()) + ": " +
                               zip.substr(zip.find_last_of('\\') + 1), false);
                show_file(zip);
            } else if (empty) set_message(a, game + " has no saves yet.", false);
            else set_message(a, "The saves couldn't be backed up: " + err, true);
        }
    }
    tip(("A copy of this game's saves in a zip in " + std::string(backup_place()) + ".\n" + where).c_str());
    ImGui::SameLine();
    static std::string pickZip, pickFor;
    if (ImGui::Button("Restore saves...")) {
        std::string f;
        if (pick_file(f, L"Choose a saves backup (a zip Athelas made)", L"Zip files", L"*.zip")) {
            pickZip = f; pickFor = saves;
            ImGui::OpenPopup("Restore saves?");
        }
    }
    tip("Puts a backup back. Your current saves are backed up first, so nothing is lost.");
    ImGui::SameLine();
    if (ImGui::Button("Saves")) open_folder(saves);
    tip(where.c_str());
    if (busy) ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Logs")) {
        std::string n = session_newest(logs_dir(), logGame.empty() ? game : logGame);   // this game's, not the newest of all
        if (n.empty()) open_folder(logs_dir()); else show_file(n);
    }
    if (!shaders.empty()) {
        ImGui::SameLine();
        if (a.running) ImGui::BeginDisabled();
        if (ImGui::Button("Clear shaders...")) {
            if (!folder_has_files(shaders)) set_message(a, game + " has no saved shaders to clear.", false);
            else ImGui::OpenPopup("Clear shaders?");
        }
        if (a.running) ImGui::EndDisabled();
    }

    ImGui::SetNextWindowSize(ImVec2(S(560), 0));
    if (ImGui::BeginPopupModal("Restore saves?", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::PushTextWrapPos(0);
        ImGui::Text("Put back the saves in %s?", pickZip.substr(pickZip.find_last_of('\\') + 1).c_str());
        ImGui::TextUnformatted(running_on_wine()
            ? "The saves there now are replaced. They are backed up to a zip in the Backups folder beside Athelas first "
              "(\"before restore\"), so you can go back."
            : "The saves there now are replaced. They are backed up to a zip on your desktop first "
              "(\"before restore\"), so you can go back.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (ImGui::Button("Restore", ImVec2(S(150), 0))) {
            std::string before, err;
            if (a.running) set_message(a, "Close the game first: the saves weren't restored.", true);   // started since the box opened
            else if (restore_folder(pickZip, pickFor, game, before, err))
                set_message(a, before.empty() ? "Saves restored." : "Saves restored. The ones before are in " + before.substr(before.find_last_of('\\') + 1) + " in " + backup_place() + ".", false);
            else set_message(a, "The saves weren't restored: " + err, true);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(S(150), 0)) || dialog_back()) ImGui::CloseCurrentPopup();
        ImGui::SetItemDefaultFocus();
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowSize(ImVec2(S(560), 0));
    if (ImGui::BeginPopupModal("Clear shaders?", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::PushTextWrapPos(0);
        ImGui::Text("Clear the saved shaders of %s?", game.c_str());
        ImGui::TextUnformatted("The next start builds them again, so expect some stutter the first time, as on a new PC. "
                               "The folder is set aside (renamed), not deleted. Your saves and settings aren't touched.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (ImGui::Button("Clear", ImVec2(S(150), 0))) {
            std::string to, err;
            if (shaders_set_aside(shaders, to, err)) set_message(a, "Shaders cleared (set aside as " + to.substr(to.find_last_of('\\') + 1) + ").", false);
            else set_message(a, err, true);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(S(150), 0)) || dialog_back()) ImGui::CloseCurrentPopup();
        ImGui::SetItemDefaultFocus();
        ImGui::EndPopup();
    }
}

// The Third Age: a save from the PS2 version into one of the game's own save slots (#129, ta_import.h). The slot is
// replaced, so every save of the game is backed up to a zip first, as Restore saves does.
void ta_import_section(App &a)
{
    static std::vector<unsigned char> block;
    static std::vector<TaSlot> slots;
    static std::string ps2Place;
    static unsigned ps2Seconds = 0;
    static int pick = 0;
    bool busy = a.running != NULL || xbox_port_running();
    if (busy) ImGui::BeginDisabled();
    if (ImGui::Button("Import a PS2 save...")) {
        std::string f, err;
        if (pick_file(f, L"Choose a save of The Third Age from the PS2 (taken off the memory card)", L"All files", L"*.*")) {
            if (!ta_ps2_block(f, block, err)) set_message(a, "The PS2 save wasn't imported: " + err + ".", true);
            else {
                ta_block_info(block.data(), ps2Place, ps2Seconds);
                slots = ta_slots(tt_saves_dir());
                pick = 0;
                if (slots.empty())
                    set_message(a, "Save once in The Third Age first (any slot): the PS2 save goes into a slot the game made.", true);
                else ImGui::OpenPopup("Import PS2 save?");
            }
        }
    }
    if (busy) ImGui::EndDisabled();
    tip("Brings a save from the PS2 version into one of your save slots here, to play on from where you were.\n"
        "Take the save off the memory card first (with PCSX2's memory card tools, or as a .psu export).\n"
        "The slot you pick is replaced, so make a save in the game to use for it. All your saves are backed up\n"
        "to a zip first.");

    ImGui::SetNextWindowSize(ImVec2(S(620), 0));
    if (ImGui::BeginPopupModal("Import PS2 save?", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::PushTextWrapPos(0);
        ImGui::Text("PS2 save: %s, %s played.", ps2Place.c_str(), ta_play_time(ps2Seconds).c_str());
        ImGui::TextUnformatted("Put it in place of this save:");
        ImGui::PopTextWrapPos();
        for (int i = 0; i < (int)slots.size(); i++) {
            std::string l = slots[i].place + ", " + ta_play_time(slots[i].seconds) + " played##" + slots[i].id;
            if (ImGui::RadioButton(l.c_str(), pick == i)) pick = i;
        }
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(running_on_wine()
            ? "That save is replaced. All your Third Age saves are backed up to a zip in the Backups folder beside Athelas first."
            : "That save is replaced. All your Third Age saves are backed up to a zip on your desktop first.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (ImGui::Button("Import", ImVec2(S(150), 0))) {
            std::string zip = backup_name(tp().game), err;
            int n = 0;
            bool timeShown = false;
            if (a.running || xbox_port_running()) set_message(a, "Close the game first: the PS2 save wasn't imported.", true);
            else if (pick < 0 || pick >= (int)slots.size()) set_message(a, "No save was picked.", true);
            else if (!backup_folder(tt_saves_dir(), zip, n, err, tp().game))
                set_message(a, "The PS2 save wasn't imported: your saves couldn't be backed up first (" + err + ").", true);
            else if (!ta_import(slots[pick], block, timeShown, err))
                set_message(a, "The PS2 save wasn't imported: " + err + ". Your saves are backed up in " +
                               zip.substr(zip.find_last_of('\\') + 1) + ".", true);
            else
                set_message(a, "PS2 save imported (" + ps2Place + ", " + ta_play_time(ps2Seconds) + "). Your saves before are in " +
                               zip.substr(zip.find_last_of('\\') + 1) + " in " + backup_place() + ".", false);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(S(150), 0)) || dialog_back()) ImGui::CloseCurrentPopup();
        ImGui::SetItemDefaultFocus();
        ImGui::EndPopup();
    }
}
