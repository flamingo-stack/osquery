/**
 * Copyright (c) 2014-present, The osquery authors
 *
 * This source code is licensed as defined by the LICENSE file found in the
 * root directory of this source tree.
 *
 * SPDX-License-Identifier: (Apache-2.0 OR GPL-2.0-only)
 */

#include <gtest/gtest.h>

#include <filesystem>

#include <boost/filesystem.hpp>

#include <osquery/tables/system/windows/startup_items.h>

namespace osquery {
namespace tables {

namespace {

const std::string kMachine = "HKEY_LOCAL_MACHINE";
const std::string kFirstUser = "HKEY_USERS\\S-1-5-21-1-2-3-1001";
const std::string kSecondUser = "HKEY_USERS\\S-1-5-21-1-2-3-1002";
const std::string kFirstSid = "S-1-5-21-1-2-3-1001";
const std::string kSecondSid = "S-1-5-21-1-2-3-1002";
const std::string kRun = "\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run";
const std::string kRun32 =
    "\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Run";
const std::string kApproved =
    "\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved"
    "\\";
const std::string kUserStartup =
    "\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu\\Programs\\Startup";
const std::string kMachineStartup =
    "C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs\\Startup";
const std::string kDisabled = "030000000000000000000000";
const std::string kEnabled = "02000000F0486E47318CDD01";

Row startupEntry(const std::string& source, const std::string& name) {
  return {{"key", source}, {"name", name}};
}

Row startupApproval(const std::string& hive,
                    const std::string& bucket,
                    const std::string& name,
                    const std::string& data,
                    const std::string& type = "REG_BINARY") {
  return {
      {"key", hive + kApproved + bucket},
      {"name", name},
      {"type", type},
      {"data", data},
  };
}

} // namespace

TEST(StartupApprovalTests, sharedNameIsScopedToTheRegistryHiveAndView) {
  QueryData entries{
      startupEntry(kFirstUser + kRun, "Inventory"),
      startupEntry(kSecondUser + kRun, "Inventory"),
      startupEntry(kMachine + kRun, "Inventory"),
      startupEntry(kMachine + kRun32, "Inventory"),
      startupEntry(kFirstUser + kRun + "Once", "Inventory"),
  };
  const QueryData approvals{
      startupApproval(kFirstUser, "Run", "inventory", kDisabled),
      startupApproval(kMachine, "run32", "Inventory", kDisabled),
      startupApproval(kSecondUser, "Run", "Orphan", kDisabled),
  };

  assignStartupApprovalStatuses(entries, approvals, {});

  ASSERT_EQ(entries.size(), 5);
  EXPECT_EQ(entries[0].at("status"), "disabled");
  EXPECT_EQ(entries[1].at("status"), "enabled");
  EXPECT_EQ(entries[2].at("status"), "enabled");
  EXPECT_EQ(entries[3].at("status"), "disabled");
  EXPECT_EQ(entries[4].at("status"), "enabled");
}

TEST(StartupApprovalTests, startupFoldersUseTheirActualProfileAndOwnBucket) {
  QueryData entries{
      startupEntry("C:\\Users\\FIRST" + kUserStartup, "Report.lnk"),
      startupEntry("C:\\Users\\Second" + kUserStartup, "Report.lnk"),
      startupEntry(kMachineStartup, "Report.lnk"),
      startupEntry(kFirstUser + kRun, "Report.lnk"),
  };
  const QueryData approvals{
      startupApproval(kFirstUser, "StartupFolder", "report.LNK", kDisabled),
  };
  const QueryData profiles{
      {{"directory", "c:\\users\\first\\"}, {"uuid", kFirstSid}},
      {{"directory", "C:\\Users\\Second"}, {"uuid", kSecondSid}},
  };

  assignStartupApprovalStatuses(entries, approvals, profiles);

  ASSERT_EQ(entries.size(), 4);
  EXPECT_EQ(entries[0].at("status"), "disabled");
  EXPECT_EQ(entries[1].at("status"), "enabled");
  EXPECT_EQ(entries[2].at("status"), "enabled");
  EXPECT_EQ(entries[3].at("status"), "enabled");
}

TEST(StartupApprovalTests, unresolvedOrConflictingApprovalDoesNotHideEntries) {
  const std::string directory = "C:\\Users\\First";
  QueryData entries{
      startupEntry(directory + kUserStartup, "Report.lnk"),
      startupEntry(kFirstUser + kRun, "Inventory"),
      startupEntry(kFirstUser + kRun, "Unreadable"),
      startupEntry(kFirstUser + kRun, "Mismatched type"),
      startupEntry(kFirstUser + kRun, "No approval"),
  };
  const QueryData approvals{
      startupApproval(kFirstUser, "StartupFolder", "Report.lnk", kDisabled),
      startupApproval(kFirstUser, "Run", "inventory", kDisabled),
      startupApproval(kFirstUser, "Run", "Inventory", kEnabled),
      startupApproval(kFirstUser, "Run", "Unreadable", "031"),
      startupApproval(
          kFirstUser, "Run", "Mismatched type", kDisabled, "REG_SZ"),
  };
  const QueryData profiles{
      {{"directory", directory}, {"uuid", kFirstSid}},
      {{"directory", directory}, {"uuid", kSecondSid}},
  };

  assignStartupApprovalStatuses(entries, approvals, profiles);

  ASSERT_EQ(entries.size(), 5);
  for (const auto& entry : entries) {
    EXPECT_EQ(entry.at("status"), "enabled");
  }
}

struct StartupItemsTests : testing::Test {
  Row r;
  std::error_code ec;
  std::filesystem::path tmp;

  void SetUp() {
    tmp =
        std::filesystem::temp_directory_path(ec) /
        boost::filesystem::unique_path("osquery-startup-items-%%%%%").string();
    ASSERT_FALSE(ec);
    std::filesystem::create_directories(tmp, ec);
    ASSERT_FALSE(ec);
  }

  void TearDown() {
    // reset Row each test
    r = {};
    ec = {};
    std::filesystem::remove_all(tmp, ec);
  }
};

TEST_F(StartupItemsTests, test_no_path) {
  auto path = std::string{};
  ASSERT_FALSE(parseStartupPath(path, r));
  EXPECT_TRUE(r.empty());
}

TEST_F(StartupItemsTests, test_path_no_spaces) {
  auto path = std::string{"C:\\Windows\\System32\\cmd.exe"};
  ASSERT_TRUE(parseStartupPath(path, r));
  EXPECT_EQ(r["path"], "C:\\Windows\\System32\\cmd.exe");
}

TEST_F(StartupItemsTests, test_path_no_spaces_with_argument) {
  auto path = std::string{"C:\\Windows\\System32\\cmd.exe /r /c"};
  ASSERT_TRUE(parseStartupPath(path, r));
  EXPECT_EQ(r["path"], "C:\\Windows\\System32\\cmd.exe");
  EXPECT_EQ(r["args"], "/r /c");
}

TEST_F(StartupItemsTests, test_path_with_spaces) {
  auto file = tmp / "path with spaces";
  file.make_preferred();
  std::filesystem::create_directories(file);

  file /= "startup_item.exe";
  file.make_preferred();
  {
    std::ofstream out(file);
    ASSERT_TRUE(out.is_open());
    out << "";
  }
  ASSERT_TRUE(parseStartupPath(file.string(), r));
  EXPECT_EQ(r["path"], file.string());
  EXPECT_EQ(r["args"], "");
}

TEST_F(StartupItemsTests, test_path_with_spaces_and_args) {
  auto file = tmp / "spaces in path";
  file.make_preferred();
  std::filesystem::create_directories(file);

  file /= "startup_item.exe";
  file.make_preferred();
  {
    std::ofstream out(file);
    ASSERT_TRUE(out.is_open());
    out << "";
  }
  ASSERT_TRUE(parseStartupPath(file.string() + " /a /b", r));
  EXPECT_EQ(r["path"], file.string());
  EXPECT_EQ(r["args"], "/a /b");
}

TEST_F(StartupItemsTests, test_quoted_path_with_spaces_and_args) {
  auto file = tmp / "spaces in path";
  file.make_preferred();
  std::filesystem::create_directories(file);

  file /= "startup_item.exe";
  file.make_preferred();
  {
    std::ofstream out(file);
    ASSERT_TRUE(out.is_open());
    out << "";
  }
  ASSERT_TRUE(parseStartupPath("\"" + file.string() + "\" /g /h", r));
  EXPECT_EQ(r["path"], file.string());
  EXPECT_EQ(r["args"], "/g /h");
}

TEST_F(StartupItemsTests, test_non_existing_path) {
  auto file = tmp / "spaces in path" / "startup_item.exe";
  file.make_preferred();

  ASSERT_FALSE(parseStartupPath(file.string() + " /g /h", r));
  EXPECT_TRUE(r.empty());
}

TEST_F(StartupItemsTests, test_quoted_non_existing_path) {
  auto file = tmp / "spaces in path" / "startup_item.exe";
  file.make_preferred();

  ASSERT_FALSE(parseStartupPath("\"" + file.string() + "\" /g /h", r));
  EXPECT_TRUE(r.empty());
}

TEST_F(StartupItemsTests, test_status_enabled) {
  EXPECT_FALSE(isStartupItemDisabled(""));
  EXPECT_FALSE(isStartupItemDisabled("020000000000000000000000"));
  EXPECT_FALSE(isStartupItemDisabled("0200000070D3C6E8A1B4D901"));
  EXPECT_FALSE(isStartupItemDisabled("060000000000000000000000"));
}

TEST_F(StartupItemsTests, test_status_disabled) {
  EXPECT_TRUE(isStartupItemDisabled("010000000000000000000000"));
  EXPECT_TRUE(isStartupItemDisabled("030000000000000000000000"));
  EXPECT_TRUE(isStartupItemDisabled("0300000070D3C6E8A1B4D901"));
  EXPECT_TRUE(isStartupItemDisabled("070000000000000000000000"));
}
} // namespace tables
} // namespace osquery
