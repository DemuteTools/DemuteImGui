// SPDX-License-Identifier: MIT
//
// Headless test of the `theme` target: a Dear ImGui context with NO backend (no window, no GL, no
// platform layer), the theme applied, then frames that draw every widget and every icon. It passes
// when the frames run to the end without an assertion (ImGui asserts on a misuse: unbalanced
// Push/Pop, bad ID stack...) and when the draw lists carry geometry.
//
// Dear ImGui 1.92 needs a texture-capable renderer to build its atlas; this test plays that part
// by flagging the (absent) backend as RendererHasTextures and answering the atlas' texture
// requests itself with CPU memory.

#include <imgui.h>
#include <imgui_internal.h>

#include <cmath>

#include <cstdio>
#include <cstring>
#include <vector>

#include "fold_scope_buttons.h"
#include "library_icons.h"
#include "sound_node_type.h"
#include "ui_flow.h"
#include "ui_flow_math.h"
#include "ui_fold_all.h"
#include "ui_theme.h"

using namespace rav;

namespace {

int g_fail = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);     \
            ++g_fail;                                                    \
        }                                                                \
    } while (0)

// The part of a backend that 1.92 asks of one: give each texture of the atlas a (fake) id.
void ServiceTextures(ImDrawData* dd)
{
    if (!dd->Textures) return;
    for (ImTextureData* tex : *dd->Textures) {
        if (tex->Status == ImTextureStatus_WantCreate) {
            tex->SetTexID(static_cast<ImTextureID>(1));
            tex->SetStatus(ImTextureStatus_OK);
        } else if (tex->Status == ImTextureStatus_WantUpdates) {
            tex->SetStatus(ImTextureStatus_OK);
        } else if (tex->Status == ImTextureStatus_WantDestroy) {
            tex->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}

ImFont* AddRoleFont(ImGuiIO& io, float px)
{
    ImFontConfig cfg;
    cfg.SizePixels = px;
    return io.Fonts->AddFontDefault(&cfg);
}

void DrawIcons(ImDrawList* dl)
{
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float s = ui::IconPx();
    // Every Library icon (LibraryGlyph, kGlyphAudioBus last), every tool icon (ToolGlyph), the four node types.
    for (int g = kGlyphSound; g <= kGlyphAudioBus; ++g) {
        DrawLibraryGlyph(dl, p, s, g, ui::kMuted);
        p.x += s + 4.0f;
    }
    DrawEventGlyph(dl, ImVec2(p.x + 5.0f, p.y + 5.0f), 9.0f, kGlyphEvAttached);
    p.x += 14.0f;
    DrawLinkGlyph(dl, p, s, ui::kAccentInk);
    p.x += s + 4.0f;
    for (int g = kToolCross; g <= kToolPopOut; ++g) {
        DrawToolGlyph(dl, p, s, g, ui::kText);
        DrawToolGlyphAt(dl, ImVec2(p.x + s * 0.5f, p.y + s * 2.0f), 4.0f, g, ui::kAccent);
        p.x += s + 4.0f;
    }
    const SoundNodeType types[] = {SoundNodeType::Sound, SoundNodeType::Random, SoundNodeType::Blend,
                                   SoundNodeType::Switch};
    for (SoundNodeType t : types) {
        DrawNodeTypeGlyph(dl, p, s, t, ui::kAccentInk);
        CHECK(GlyphOfType(t) >= kGlyphSound && GlyphOfType(t) <= kGlyphSwitch);
        const ui::Icon a = TypeIcon(t), b = TypeIconInk(t);
        CHECK(a.fn != nullptr && b.fn != nullptr);
        p.x += s + 4.0f;
    }
    ImGui::Dummy(ImVec2(p.x - ImGui::GetCursorScreenPos().x, s * 3.0f));
}

void DrawWidgets(int frame)
{
    static float  fader = 0.5f;
    static double num = 1.5;
    static char   text[64] = "Footsteps";
    static char   hint[64] = "";
    static bool   on = true, sw = false, chk = false;
    static int    seg = 0, tab = 0, tri = 1, combo_pick = 0;
    static float  rgb[3] = {0.2f, 0.5f, 0.9f};

    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(480, 900));
    ImGui::Begin("headless", nullptr, ImGuiWindowFlags_NoSavedSettings);

    // Text and tags.
    ui::Caption("Caption");
    ui::GroupCaption("Group");
    ui::SubText("Sub text");
    ui::ToneText("Tone text", ui::kMuted, true, 200.0f);
    ui::Tag("proj", ui::TagTone::Project);
    ImGui::SameLine();
    ui::Tag("bad", ui::TagTone::Bad, ui::kBad);
    ImGui::SameLine();
    ui::SmallTag("small");
    ImGui::SameLine();
    {
        ImDrawList* tdl = ImGui::GetWindowDrawList();
        const ImVec2 tp = ImGui::GetCursorScreenPos();
        const float  tw = ui::DrawSmallTagTone(tdl, tp, "both", ui::kBoth, ui::kBothLine, ui::kBothSoft);
        CHECK(tw > 0.0f);
        ImGui::Dummy(ImVec2(tw, ui::SmallTagHeight()));
    }
    ImGui::SameLine();
    ui::CountChip("12");
    ui::StateTag(ui::kOk, "state");
    CHECK(ui::TagWidth("proj") > 0.0f);

    // Buttons.
    ui::PrimaryButton("Primary");
    ImGui::SameLine();
    ui::SolidButton("Solid");
    ImGui::SameLine();
    ui::ToggleButton("Toggle", on);
    ImGui::SameLine();
    {  // RAW 18.6: lit, the button keeps the off button's width (its bold label in the same room).
        ui::ToggleButton("Same width##off", false);
        const float off_w = ImGui::GetItemRectSize().x;
        ImGui::SameLine();
        ui::ToggleButton("Same width##on", true);
        const float on_w = ImGui::GetItemRectSize().x;
        CHECK(on_w > off_w - 0.5f && on_w < off_w + 0.5f);
        ImGui::SameLine();
    }
    {  // Only a yes / no setting glows: lit, YesNoButton draws more than ToggleButton (its glow) while the
       // glow is up, and the same width; ToggleButton (a choice among options) never glows.
        ImDrawList* bdl = ImGui::GetWindowDrawList();
        const double saved_time = GImGui->Time;
        GImGui->Time = 1.6;  // the glow at its peak (half its 3.2 s period)
        ImGui::NewLine();     // a row of its own: a button never shrinks to the room left
        int vtx = bdl->VtxBuffer.Size;
        ui::ToggleButton("Choice##on", true);
        const int choice_vtx = bdl->VtxBuffer.Size - vtx;
        const float choice_w = ImGui::GetItemRectSize().x;
        ImGui::SameLine();
        vtx = bdl->VtxBuffer.Size;
        ui::YesNoButton("Choice##yesno", true);
        const int yesno_vtx = bdl->VtxBuffer.Size - vtx;
        const float yesno_w = ImGui::GetItemRectSize().x;
        CHECK(yesno_w > choice_w - 0.5f && yesno_w < choice_w + 0.5f);
        CHECK(yesno_vtx > choice_vtx);
        ImGui::SameLine();
        vtx = bdl->VtxBuffer.Size;
        ui::YesNoButton("Choice##yesnooff", false);  // off: the solid button, no glow
        const int off_vtx = bdl->VtxBuffer.Size - vtx;
        CHECK(off_vtx <= choice_vtx);
        GImGui->Time = saved_time;
        ImGui::SameLine();
    }
    ui::ChipButton("Chip", ImVec2(0, 0), true);
    ImGui::SameLine();
    ui::SplitChip("Split chip", ToolIcon(kToolPlus), true, frame % 2 == 0, true, frame % 2 == 1);
    ImGui::SameLine();
    CHECK(ui::SplitChipWidth("Split chip") > 0.0f && ui::SplitChipWidth("Split chip", true, 40.0f) > 0.0f);
    ui::LinkButton("Link");
    ImGui::SameLine();
    ui::HelpMark("help", "A help mark");
    ui::AddButton("Add", ImVec2(0, 0), "A");
    ImGui::SameLine();
    ui::ConfirmButton("Confirm");
    ImGui::SameLine();
    ui::ToneButton("Tone", ui::TagTone::Warn);
    ui::FittedButton("Fitted");
    ImGui::SameLine();
    ui::IconOnlyButton("##ion", ToolIcon(kToolGear), "Gear");
    ImGui::SameLine();
    ui::IconButton(LibraryIcon(kGlyphSpeaker), "Speaker");
    ui::MenuButton("Menu");
    ImGui::Button("Plain");

    // Choice widgets.
    const char* labels[] = {"One", "Two", "Three"};
    const ui::Icon icons[] = {TypeIcon(SoundNodeType::Sound), TypeIcon(SoundNodeType::Random),
                              TypeIcon(SoundNodeType::Blend)};
    ui::Segmented("seg", labels, 3, &seg, 0.0f, -1, icons);
    const float seg_h = ImGui::GetItemRectSize().y;
    // SegmentedSized: taller options (never below ControlH()); Segmented unchanged beside it.
    ui::SegmentedSized("segbig", labels, 3, &seg, ui::Dp(36.0f));
    CHECK(ImGui::GetItemRectSize().y > seg_h + ui::Dp(10.0f));
    ui::SegmentedSized("segsmall", labels, 3, &seg, 1.0f);
    CHECK(ImGui::GetItemRectSize().y > seg_h - 0.5f && ImGui::GetItemRectSize().y < seg_h + 0.5f);
    // Meter: one item ControlH() high, the width asked for (or the room left).
    ui::Meter("meter", 3, 4, "3 / 4");
    CHECK(ImGui::GetItemRectSize().y > ui::ControlH() - 0.5f && ImGui::GetItemRectSize().y < ui::ControlH() + 0.5f);
    ui::Meter("meterfull", 4, 4, "4 / 4", ui::Dp(120.0f));
    CHECK(ImGui::GetItemRectSize().x > ui::Dp(120.0f) - 0.5f && ImGui::GetItemRectSize().x < ui::Dp(120.0f) + 0.5f);
    ui::Meter("meternolimit", 2, 0, "2 / -");
    // LevelMeter: one item ControlH() high; a text column wider than the text keeps the width asked for.
    ui::LevelMeterOpts lm;
    lm.min_db = -60.0f;
    lm.max_db = 0.0f;
    lm.hold_db = -12.0f;
    lm.has_low = true;
    lm.low_db = -15.0f;
    lm.has_high = true;
    lm.high_db = -13.0f;
    lm.text_w = ui::Dp(80.0f);
    lm.width = ui::Dp(200.0f);
    ui::LevelMeter("level", -20.0f, "-12.0", lm);
    CHECK(ImGui::GetItemRectSize().y > ui::ControlH() - 0.5f && ImGui::GetItemRectSize().y < ui::ControlH() + 0.5f);
    CHECK(ImGui::GetItemRectSize().x > ui::Dp(200.0f) - 0.5f && ImGui::GetItemRectSize().x < ui::Dp(200.0f) + 0.5f);
    ui::LevelMeter("levelsilent", -INFINITY, "-inf");  // silence, no hold, no target: an empty track
    ui::Switch("sw", sw);
    ui::Checkbox("Check", &chk);
    ui::TriCheckbox("tri", tri);
    ui::VerticalTabs("vt", labels, 3, &tab);

    // Numbers and fields.
    ui::DragNumber("num", &num, 0.1, 2, "dB");
    // The number's alignment: Right by default (RAV unchanged), Centre once set.
    CHECK(ui::GetNumberAlign() == ui::NumberAlign::Right);
    ui::SetNumberAlign(ui::NumberAlign::Centre);
    CHECK(ui::GetNumberAlign() == ui::NumberAlign::Centre);
    ui::DragNumber("num_c", &num, 0.1, 2, "dB", 80.0f);
    ui::SetNumberAlign(ui::NumberAlign::Right);
    ui::Fader("fader", &fader, 0.0f, 1.0f, 200.0f);
    ui::TextField("tf", "hint", text, sizeof text);
    ui::TextField("tf2", "empty hint", hint, sizeof hint);
    ui::AddField("af", "add", hint, sizeof hint);
    ui::TitleField("title", text, sizeof text);
    ui::RenameField("ren", text, sizeof text);
    ui::ColorSwatchButton("col", rgb, "Colour");
    const ImU32 pal[] = {ui::kAccent, ui::kOk, ui::kWarn, ui::kBad};
    int picked = -1;
    ui::SwatchPalette("pal", pal, 4, ui::kOk, &picked);

    // Combos.
    if (ui::BeginComboStyled("combo", labels[combo_pick])) {
        ImGui::Selectable("One");
        ui::EndComboStyled();
    }
    if (ui::BeginChipCombo("chipcombo", "chip")) {
        ImGui::Selectable("x");
        ui::EndChipCombo();
    }
    ui::SelectField("sel", "Label", "value");

    // Rows, chevron, labels.
    ui::SelectRow("A row", frame % 2 == 0);
    // The list density: Normal (the default) is RowH(), Compact is ControlH(); SelectRow follows it.
    CHECK(ui::GetListDensity() == ui::ListDensity::Normal && ui::ListRowH() == ui::RowH());
    CHECK(ImGui::GetItemRectSize().y == ui::RowH());
    ui::SetListDensity(ui::ListDensity::Compact);
    CHECK(ui::ListRowH() == ui::ControlH() && ui::ListRowH() < ui::RowH());
    ui::SelectRow("A compact row", false);
    CHECK(ImGui::GetItemRectSize().y == ui::ControlH());
    ui::SetListDensity(ui::ListDensity::Normal);
    CHECK(ui::ListRowH() == ui::RowH());
    ui::Chevron("chev", true);
    ImGui::SameLine();
    ui::Chevron("chev2", false);
    ui::LabelRow("Label", 100.0f);
    ImGui::TextUnformatted("beside");
    ui::FitText("Some text that may be cut when the window is narrow");
    ui::ClampedText("A hint long enough to wrap over two lines\nand then be cut on the last one, in a narrow "
                    "window or a wide one, whatever its width may be today",
                    ui::kMuted, 2);
    ui::ClampedText("Short", ui::kMuted, 2, true);
    CHECK(ui::TextWidth("abc") > 0.0f && ui::ButtonWidth("abc") > 0.0f);

    // Containers: card, well, toolbar, confirm band, pane, section, sentence.
    ui::Card card;
    ui::BeginCard(card);
    ImGui::TextUnformatted("In a card");
    ui::EndCard(card, ui::kSurface, ui::kStroke);

    ui::Well well;
    ui::BeginWell(well);
    ImGui::TextUnformatted("In a well");
    ui::EndWell(well);
    ui::BeginToolbar(well);
    ImGui::Button("tb");
    ui::EndToolbar(well);

    ui::ConfirmBand band;
    ui::BeginConfirmBand(band);
    ImGui::TextUnformatted("Sure?");
    ui::EndConfirmBand(band);
    // The muted band: a short text, a long one cut to a narrow room, without a tip.
    ui::MutedBand("mband", "Wwise closed \xC2\xB7 last read 21:58", "The last read, kept on this machine");
    ui::MutedBand("mband_cut", "A very long state line that cannot fit in forty pixels", "tip", ui::kWarn, 40.0f);
    const float before_y = ImGui::GetCursorScreenPos().y;
    ui::MutedBand("mband_none", "No tip");
    CHECK(ImGui::GetCursorScreenPos().y >= before_y + ui::ControlH());

    if (ui::BeginPane("pane", ImVec2(200, 60))) {
        ImGui::TextUnformatted("pane");
    }
    ui::EndPane();
    if (ui::BeginListPane("lpane", ImVec2(200, 50))) {
        ImGui::TextUnformatted("list pane");
    }
    ui::EndListPane();

    ui::BeginFoldScope("scope");
    ui::FoldScopeBar("scope");
    ui::Section sec;
    if (ui::BeginSection(sec, "Section")) {
        ImGui::TextUnformatted("body");
        const char* sl[] = {"A", "B"};
        ui::Sentence s = ui::MakeSentence(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().x + 300.0f,
                                          ui::SentenceColumnWidth(sl, 2));
        ui::SentenceRow(s, "A");
        ui::SentenceChip(s, 40.0f);
        ImGui::Button("chip");
        ImGui::NewLine();
    }
    ui::EndSection(sec);
    ui::EndFoldScope();

    // Tooltips, splitter, keycap, ellipsis, vertical text, fold triangle, dashed rect.
    ImGui::Button("hover me");
    ui::ItemTipText("tip");
    ui::SplitterBar("split", ImVec2(4, 20));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ui::KeyCap(dl, p, "Ctrl");
    ui::EllipsisText(dl, ImVec2(p.x, p.y + 20), p.x + 60.0f, ui::kText, "A very long text indeed");
    ui::DrawFoldTriangle(dl, ImVec2(p.x + 100, p.y + 10), true, ui::kMuted);
    ui::DashedRect(dl, ImVec2(p.x + 120, p.y), ImVec2(p.x + 160, p.y + 20), ui::kStrokeStrong);
    ui::RowBackground(dl, ImVec2(p.x + 170, p.y), ImVec2(p.x + 260, p.y + 20), ui::kRowSelected);
    ImGui::Dummy(ImVec2(300, 44));
    CHECK(!ui::EllipsizeToWidth(nullptr, "A very long text indeed", 60.0f).empty());
    {   // middle ellipsis: the start and the end kept, whole characters, fits
        const std::string name = "AKE_SCA__SFX_Creature_Combat_Death02_VOX";
        ImFont* f = ImGui::GetFont();
        CHECK(ui::EllipsizeMiddleToWidth(f, name, 10000.0f) == name);
        const std::string m = ui::EllipsizeMiddleToWidth(f, name, 120.0f);
        CHECK(m.find("...") != std::string::npos);
        CHECK(m.rfind("AKE", 0) == 0);
        CHECK(m.size() >= 4 && m.compare(m.size() - 4, 4, "_VOX") == 0);
        CHECK(f->CalcTextSizeA(f->LegacySize, FLT_MAX, 0.0f, m.c_str()).x <= 120.0f);
        CHECK(ui::EllipsizeMiddleToWidth(f, name, 1.0f).empty());
    }

    // Menu popup (opened on the first frame).
    if (frame == 0) ImGui::OpenPopup("menu");
    if (ui::BeginMenuPopup("menu")) {
        ui::MenuCaption("Caption");
        ui::MenuEntry("Entry", "Ctrl+E");
        ui::IconMenuItem(ToolIcon(kToolPlus), "With icon");
        if (ui::BeginSubMenu("Sub")) {
            ui::MenuEntry("Inner");
            ImGui::EndMenu();
        }
        ui::MenuSeparator();
        ui::EndMenuPopup();
    }

    // Confirm bubble over a button (opened on the third frame, after the menu popup closed).
    ui::SolidButton("Delete");
    const ImVec2 anchor(ImGui::GetItemRectMax().x, ImGui::GetItemRectMin().y);
    if (frame == 2) ImGui::OpenPopup("bubble");
    if (ui::BeginConfirmBubble("bubble", anchor)) {
        ImGui::TextUnformatted("Delete it?");
        ui::EndConfirmBubble();
    }

    // Icons.
    DrawIcons(dl);

    ImGui::End();

    // Floating pieces outside the window.
    if (ui::BeginOverlay("overlay", ImVec2(500, 10))) {
        ImGui::TextUnformatted("overlay");
        ui::EndOverlay();
    }
    if (ui::BeginToast("toast", ImVec2(300, 880))) {
        ui::ToastNote("toast");
        ui::EndToast();
    }
}

// ui_list.h: the standard gestures of a list. Two lists (A primary, B) in a focused window, frames driven by
// real mouse and key events: Ctrl+A goes to the list with the keyboard only, never while a text field types.
struct TwoLists {
    ui::ListKeysState a, b;
    bool typing = false;
};

TwoLists ListFrame(ImGuiIO& io, bool field_active, bool b_multi = true)
{
    TwoLists r;
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(600, 400));
    ImGui::Begin("##lists", nullptr, ImGuiWindowFlags_NoDecoration);
    ImGui::SetCursorScreenPos(ImVec2(10, 10));
    ImGui::Dummy(ImVec2(200, 100));
    ui::ListKeysOpts pa;
    pa.primary = true;
    r.a = ui::ListKeys("A", ImVec2(10, 10), ImVec2(210, 110), pa);
    ImGui::SetCursorScreenPos(ImVec2(300, 10));
    ImGui::Dummy(ImVec2(200, 100));
    ui::ListKeysOpts pb;
    pb.multi = b_multi;
    r.b = ui::ListKeys("B", ImVec2(300, 10), ImVec2(500, 110), pb);
    ImGui::SetCursorScreenPos(ImVec2(10, 200));
    static char buf[32] = "";
    if (field_active) ImGui::SetKeyboardFocusHere();
    ImGui::InputText("##field", buf, sizeof buf);
    r.typing = ImGui::IsItemActive();
    ImGui::End();
    ImGui::Render();
    ServiceTextures(ImGui::GetDrawData());
    return r;
}

void Click(ImGuiIO& io, ImVec2 at)
{
    io.AddMousePosEvent(at.x, at.y);
    io.AddMouseButtonEvent(0, true);
}

void Release(ImGuiIO& io) { io.AddMouseButtonEvent(0, false); }

void CtrlA(ImGuiIO& io, bool down)
{
    io.AddKeyEvent(ImGuiMod_Ctrl, down);
    io.AddKeyEvent(ImGuiKey_LeftCtrl, down);
    io.AddKeyEvent(ImGuiKey_A, down);
}

void ListGestures(ImGuiIO& io)
{
    // Pure: ListPick and ListSelectAll.
    {
        const std::vector<int> order = {1, 2, 3, 4, 5};
        std::vector<int> sel;
        int anchor = 0;
        CHECK(ui::ListPick(sel, anchor, 2, order, ui::ListClick::Alone) && sel == std::vector<int>({2}) && anchor == 2);
        CHECK(ui::ListPick(sel, anchor, 4, order, ui::ListClick::Range) && sel == std::vector<int>({2, 3, 4}) && anchor == 2);
        CHECK(ui::ListPick(sel, anchor, 5, order, ui::ListClick::Toggle) && sel == std::vector<int>({2, 3, 4, 5}) && anchor == 5);
        CHECK(ui::ListPick(sel, anchor, 3, order, ui::ListClick::Toggle) && sel == std::vector<int>({2, 4, 5}));
        CHECK(ui::ListPick(sel, anchor, 1, order, ui::ListClick::Range) && sel == std::vector<int>({1, 2, 3}));
        int none = 9;  // an anchor not shown: a Range is a plain click
        CHECK(ui::ListPick(sel, none, 4, order, ui::ListClick::Range) && sel == std::vector<int>({4}) && none == 4);
        CHECK(ui::ListSelectAll(sel, order) && sel == order && !ui::ListSelectAll(sel, order));
    }
    ListFrame(io, false);
    ListFrame(io, false);
    // No click yet: the primary list A has the keyboard; Ctrl+A is its.
    CtrlA(io, true);
    TwoLists f = ListFrame(io, false);
    CHECK(f.a.has_keyboard && f.a.select_all && !f.b.has_keyboard && !f.b.select_all);
    CtrlA(io, false);
    ListFrame(io, false);
    // A click in B: B has it.
    Click(io, ImVec2(350, 50));
    f = ListFrame(io, false);
    CHECK(f.b.clicked && f.b.has_keyboard);
    Release(io);
    f = ListFrame(io, false);
    CHECK(f.b.has_keyboard && !f.a.has_keyboard);
    CHECK(ui::ListWantsSelectAll(nullptr));
    CtrlA(io, true);
    f = ListFrame(io, false);
    CHECK(f.b.select_all && !f.a.select_all);
    CtrlA(io, false);
    ListFrame(io, false);
    // A text field typing: Ctrl+A is the field's.
    ListFrame(io, true);
    f = ListFrame(io, false);
    CtrlA(io, true);
    f = ListFrame(io, false);
    CHECK(f.typing && !f.a.select_all && !f.b.select_all);
    CtrlA(io, false);
    io.AddKeyEvent(ImGuiKey_Escape, true);
    ListFrame(io, false);
    io.AddKeyEvent(ImGuiKey_Escape, false);
    // A click elsewhere (outside both lists) takes B's keyboard away: back to the primary.
    Click(io, ImVec2(550, 300));
    ListFrame(io, false);
    Release(io);
    ListFrame(io, false);  // (the key event before it: ImGui trickles the click to the next frame)
    f = ListFrame(io, false);
    CHECK(f.a.has_keyboard && !f.b.has_keyboard);
    // A list of one row at a time never selects all, and the host keeps Ctrl+A.
    Click(io, ImVec2(350, 50));
    ListFrame(io, false, false);
    Release(io);
    f = ListFrame(io, false, false);
    CHECK(f.b.has_keyboard && !ui::ListWantsSelectAll(nullptr));
    CtrlA(io, true);
    f = ListFrame(io, false, false);
    CHECK(!f.b.select_all && !f.a.select_all);
    CtrlA(io, false);
    ListFrame(io, false, false);
}

}  // namespace

int main()
{
    // ---- pure helpers (no context needed) ----
    {
        CHECK(!FoldScopeButtonsFor(1, 0).shown);
        const FoldScopeButtons b = FoldScopeButtonsFor(3, 3);
        CHECK(b.shown && !b.can_expand && b.can_collapse);
        CHECK(FoldScopeButtonsFor(3, 0).can_expand && !FoldScopeButtonsFor(3, 0).can_collapse);
    }

    IMGUI_CHECKVERSION();
    ImGuiContext* ctx = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = ImVec2(1280, 960);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;

    // One font per role, each at its mock-up size, as a host registers them.
    ui::FontSet fs;
    fs.body = AddRoleFont(io, 12);
    fs.small = AddRoleFont(io, 11);
    fs.title = AddRoleFont(io, 13);
    fs.big = AddRoleFont(io, 15);
    fs.mono = AddRoleFont(io, 12);
    fs.tiny = AddRoleFont(io, 10);
    fs.badge = AddRoleFont(io, 9);
    fs.semibold = AddRoleFont(io, 12);
    fs.caption_bold = AddRoleFont(io, 11);
    fs.heading = AddRoleFont(io, 14);
    fs.pane_title = AddRoleFont(io, 15);
    fs.mono_small = AddRoleFont(io, 11);
    fs.mono_tiny = AddRoleFont(io, 10);
    fs.mono_micro = AddRoleFont(io, 9);
    ui::SetFonts(fs);

    ui::ApplyRavTheme();
    CHECK(ui::FontBody() == fs.body && ui::FontTitle() == fs.title && ui::FontMono() == fs.mono);
    // Metrics follow the size each role was registered at (ImFont::LegacySize in 1.92).
    CHECK(fs.big->LegacySize == 15.0f && fs.badge->LegacySize == 9.0f);
    CHECK(ui::TextSizeIn(fs.big, "Xg").y > ui::TextSizeIn(fs.badge, "Xg").y);
    CHECK(ui::TextSizeIn(fs.title, "Xg").x > ui::TextSizeIn(fs.small, "Xg").x);
    CHECK(ui::TextSizeIn(nullptr, "Xg").y > 0.0f);  // a null font answers the body font
    CHECK(ui::TagHeight() > 0.0f);

    std::size_t last_vtx = 0;
    for (int frame = 0; frame < 4; ++frame) {
        io.DeltaTime = 1.0f / 60.0f;
        io.MousePos = ImVec2(40, 40);  // over a widget: hover states and tooltips
        ImGui::NewFrame();
        DrawWidgets(frame);
        ImGui::Render();
        ImDrawData* dd = ImGui::GetDrawData();
        ServiceTextures(dd);
        last_vtx = static_cast<std::size_t>(dd->TotalVtxCount);
    }
    CHECK(last_vtx > 1000);  // the frame really drew something

    // A second pass at another scale and without the role fonts (the fallback to the default font).
    ui::SetUiScale(1.5f);
    CHECK(ui::Dp(10.0f) == 15.0f);
    ui::SetFonts(ui::FontSet());
    for (int frame = 0; frame < 2; ++frame) {
        ImGui::NewFrame();
        DrawWidgets(frame + 1);
        ImGui::Render();
        ServiceTextures(ImGui::GetDrawData());
    }
    CHECK(ImGui::GetDrawData()->TotalVtxCount > 1000);

    ui::SetUiScale(1.0f);
    ListGestures(io);
    ui::ListKeysForget(ctx);
    ImGui::DestroyContext(ctx);
    if (g_fail == 0) std::printf("theme_headless_test: OK (%zu vertices in the last styled frame)\n", last_vtx);
    return g_fail == 0 ? 0 : 1;
}
