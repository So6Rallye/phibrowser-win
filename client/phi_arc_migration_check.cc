// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.
//
// LOCAL fixture check for the Arc migration selection: not for upstream.
// Runs when phi_client.dll loads with PHI_ARC_MIGRATION_CHECK=<output file>
// set, writes "ok" or one failed case per line, and does nothing otherwise.
// Expected values are frozen by hand from today's planner (never computed).

#include <windows.h>

#include <fstream>
#include <string>
#include <vector>

#include "client/phi_arc_migration.h"
#include "client/phi_uia.h"
#include "client/phi_window.h"

namespace phi_client {
namespace {

PhiImportBookmark Page(const std::string& title) {
  PhiImportBookmark b;
  b.title = title;
  b.url = "https://example.com/" + title;
  return b;
}

PhiImportBookmark Root(std::vector<PhiImportBookmark> children) {
  PhiImportBookmark root;
  root.folder = true;
  root.children = std::move(children);
  return root;
}

PhiArcSpace Space(const std::string& id,
                  std::optional<std::string> dir,
                  PhiImportBookmark root) {
  PhiArcSpace s;
  s.id = id;
  s.title = "T" + id;
  s.profile_directory = std::move(dir);
  s.root = std::move(root);
  return s;
}

PhiArcSidebar Fixture() {
  PhiArcSidebar sb;
  sb.spaces.push_back(Space("s1", "Default", Root({Page("a1"), Page("a2")})));
  sb.spaces.push_back(Space("s2", "Default", Root({Page("b1")})));
  sb.spaces.push_back(Space("s3", std::nullopt, Root({Page("c1")})));
  sb.spaces.push_back(Space("s4", "Profile 1", Root({Page("d1")})));
  sb.favorites.push_back({"Default", {Page("D1")}});
  sb.favorites.push_back({"Profile 1", {Page("W1"), Page("W2")}});
  sb.favorites.push_back({"Profile 2", {Page("S1")}});
  return sb;
}

PhiArcSidebar DefaultBoundOnly() {
  PhiArcSidebar sb;
  sb.spaces.push_back(Space("s5", std::nullopt, Root({Page("e1")})));
  return sb;
}

const std::vector<PhiChromiumProfile> kArcProfiles = {
    {"Default", "", ""}, {"Profile 1", "Work", ""}, {"Profile 2", "Side", ""}};
const std::vector<std::string> kTaken = {"Arc"};

std::vector<std::string> SpaceIds(const PhiArcMigrationPlan::Profile& p) {
  std::vector<std::string> ids;
  for (const PhiArcSpace& s : p.spaces) {
    ids.push_back(s.id);
  }
  return ids;
}

std::vector<std::string> FavTitles(const PhiArcMigrationPlan::Profile& p) {
  std::vector<std::string> t;
  for (const PhiImportBookmark& b : p.favorites) {
    t.push_back(b.title);
  }
  return t;
}

const PhiArcPreviewRow* Row(const std::vector<PhiArcPreviewRow>& rows,
                            const std::string& dir) {
  for (const PhiArcPreviewRow& r : rows) {
    if (r.profile_directory == dir) {
      return &r;
    }
  }
  return nullptr;
}

bool Ticked(const PhiArcMigrationSelection& s, const std::string& id) {
  return s.ticked_space_ids.count(id) > 0;
}

std::vector<std::string> Run() {
  std::vector<std::string> failed;
  auto expect = [&failed](bool ok, const char* name) {
    if (!ok) {
      failed.push_back(name);
    }
  };
  const PhiArcSidebar sb = Fixture();
  const PhiArcMigrationSelection all = PhiArcSelectAll(sb);

  {  // all_equals_frozen
    const PhiArcMigrationPlan p =
        PhiPlanArcMigration(sb, kArcProfiles, kTaken, all);
    bool ok = p.profiles.size() == 2;
    if (ok) {
      const auto& d = p.profiles[0];
      const auto& w = p.profiles[1];
      ok = d.source_directory == "Default" && d.source_name == "Arc" &&
           d.display_name == "Arc 2" &&
           SpaceIds(d) == std::vector<std::string>{"s1", "s2", "s3"} &&
           FavTitles(d) == std::vector<std::string>{"D1"} &&
           w.source_directory == "Profile 1" && w.source_name == "Work" &&
           w.display_name == "Work" &&
           SpaceIds(w) == std::vector<std::string>{"s4"} &&
           FavTitles(w) == std::vector<std::string>{"W1", "W2"};
    }
    ok = ok && p.space_count == 4 && p.bookmark_count == 5 &&
         p.favorite_count == 3 && p.unknown_profile_spaces == 1 &&
         p.unknown_profile_target == "Arc 2" &&
         p.favorites_left_behind == 1 &&
         p.left_behind_profiles == std::vector<std::string>{"Side"};
    expect(ok, "all_equals_frozen");
    // The 3-argument overload is today's entry point: same frozen values.
    const PhiArcMigrationPlan p3 = PhiPlanArcMigration(sb, kArcProfiles, kTaken);
    expect(p3.space_count == 4 && p3.bookmark_count == 5 &&
               p3.favorite_count == 3 && p3.profiles.size() == 2 &&
               p3.profiles[0].display_name == "Arc 2",
           "three_arg_equals_frozen");
  }
  {  // space_untick
    const auto sel = PhiArcSetSpace(all, sb, "s2", false);
    const auto rows = PhiArcPreviewRows(sb, kArcProfiles, kTaken, sel);
    const PhiArcPreviewRow* d = Row(rows, "Default");
    const auto p = PhiPlanArcMigration(sb, kArcProfiles, kTaken, sel);
    expect(d && d->tick == PhiArcTick::kMixed && p.space_count == 3 &&
               p.bookmark_count == 4,
           "space_untick");
  }
  {  // profile_toggle
    auto sel = PhiArcSetSpace(all, sb, "s2", false);
    sel = PhiArcSetProfile(sel, sb, "Default", true);
    const bool on = Ticked(sel, "s1") && Ticked(sel, "s2") && Ticked(sel, "s3");
    sel = PhiArcSetProfile(sel, sb, "Default", false);
    const bool off =
        !Ticked(sel, "s1") && !Ticked(sel, "s2") && !Ticked(sel, "s3");
    const auto p = PhiPlanArcMigration(sb, kArcProfiles, kTaken, sel);
    const bool no_default =
        p.profiles.size() == 1 && p.profiles[0].source_directory == "Profile 1";
    expect(on && off && no_default, "profile_toggle");
  }
  {  // default_bound_follows_siblings
    auto sel = PhiArcSetSpace(all, sb, "s1", false);
    sel = PhiArcSetSpace(sel, sb, "s2", false);
    const bool off = !Ticked(sel, "s3");
    sel = PhiArcSetSpace(sel, sb, "s1", true);
    const bool on = Ticked(sel, "s3");
    const auto same = PhiArcSetSpace(sel, sb, "s3", false);
    const auto rows = PhiArcPreviewRows(sb, kArcProfiles, kTaken, sel);
    const PhiArcPreviewRow* d = Row(rows, "Default");
    bool flagged = d && d->spaces.size() == 3 && d->spaces[2].id == "s3" &&
                   d->spaces[2].default_bound && !d->spaces[0].default_bound;
    expect(off && on && same.ticked_space_ids == sel.ticked_space_ids &&
               flagged,
           "default_bound_follows_siblings");
  }
  {  // default_bound_only
    const PhiArcSidebar only = DefaultBoundOnly();
    auto sel = PhiArcSelectAll(only);
    sel = PhiArcSetProfile(sel, only, "Default", false);
    const bool off = !Ticked(sel, "s5");
    sel = PhiArcSetProfile(sel, only, "Default", true);
    const bool on = Ticked(sel, "s5");
    sel = PhiArcSetSpace(sel, only, "s5", false);  // No-op: default-bound.
    const auto p = PhiPlanArcMigration(only, {}, {}, sel);
    expect(off && on && Ticked(sel, "s5") && p.space_count == 1,
           "default_bound_only");
  }
  {  // unticked_profile_not_left_behind
    const auto sel = PhiArcSetSpace(all, sb, "s4", false);
    const auto p = PhiPlanArcMigration(sb, kArcProfiles, kTaken, sel);
    expect(p.profiles.size() == 1 && p.favorites_left_behind == 1 &&
               p.left_behind_profiles == std::vector<std::string>{"Side"} &&
               p.favorite_count == 1,
           "unticked_profile_not_left_behind");
  }
  {  // nothing_ticked
    const auto p =
        PhiPlanArcMigration(sb, kArcProfiles, kTaken, PhiArcMigrationSelection{});
    expect(p.profiles.empty() && p.space_count == 0, "nothing_ticked");
  }
  {  // keep_present
    PhiArcMigrationSelection sel = all;
    sel.ticked_space_ids.insert("sX");
    sel = PhiArcKeepPresent(sel, sb);
    expect(!Ticked(sel, "sX") && Ticked(sel, "s1"), "keep_present");
  }
  {  // names_dedupe_only_ticked + no-spaces row
    const auto sel = PhiArcSetProfile(all, sb, "Default", false);
    const auto rows_off = PhiArcPreviewRows(sb, kArcProfiles, kTaken, sel);
    const auto rows_on = PhiArcPreviewRows(sb, kArcProfiles, kTaken, all);
    const PhiArcPreviewRow* off = Row(rows_off, "Default");
    const PhiArcPreviewRow* on = Row(rows_on, "Default");
    const PhiArcPreviewRow* side = Row(rows_on, "Profile 2");
    expect(off && on && off->display_name == "Arc" &&
               off->tick == PhiArcTick::kOff && on->display_name == "Arc 2" &&
               on->tick == PhiArcTick::kOn,
           "names_dedupe_only_ticked");
    expect(rows_on.size() == 3 && rows_on[0].profile_directory == "Default" &&
               rows_on[1].profile_directory == "Profile 1" && side &&
               side->no_spaces && side->display_name == "Side" &&
               side->spaces.empty(),
           "rows_order_and_no_spaces");
  }
  {  // uia_mixed_change_is_reselected
    PhiHit hit;
    hit.key = 7;
    hit.role = PhiHitRole::kToggle;
    hit.name = L"Work";
    std::vector<PhiHit> before = {hit};
    hit.mixed = true;
    std::vector<PhiHit> after = {hit};
    const PhiUiaChanges changes =
        PhiUiaDiff(PhiUiaSnapshot(before), PhiUiaSnapshot(after));
    expect(!changes.structure && changes.reselected == std::vector<int>{0},
           "uia_mixed_change_is_reselected");
  }
  return failed;
}

struct AutoRun {
  AutoRun() {
    char path[MAX_PATH] = {};
    if (!::GetEnvironmentVariableA("PHI_ARC_MIGRATION_CHECK", path, MAX_PATH)) {
      return;
    }
    const std::vector<std::string> failed = Run();
    std::ofstream out(path, std::ios::trunc);
    if (failed.empty()) {
      out << "ok\n";
    }
    for (const std::string& f : failed) {
      out << "FAIL " << f << "\n";
    }
  }
};
AutoRun g_auto_run;

}  // namespace
}  // namespace phi_client
