#include <gtest/gtest.h>
#include "catalog/SimulatorCatalog.h"
#include "catalog/WebApiCommandFetcher.h"
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

TEST(SimulatorCatalogTest, LoadsAndSearchesCommandsAndDataRefs) {
    const fs::path tmpDir = fs::temp_directory_path() / "ifr1flex_catalog_test";
    fs::remove_all(tmpDir);
    fs::create_directories(tmpDir);

    {
        std::ofstream cmds(tmpDir / "Commands.txt");
        cmds << "sim/radios/com1_standy_flip Flip COM1 standby\n";
        cmds << "sim/autopilot/heading_sync Sync heading bug\n";
    }
    {
        std::ofstream drs(tmpDir / "DataRefs.txt");
        drs << "2 1210\n";
        drs << "sim/flightmodel/position/indicated_airspeed\tfloat\tn\tkts\tIAS\n";
        drs << "sim/cockpit/autopilot/heading_mag\tfloat\ty\tdegrees\tAutopilot heading\n";
    }

    ifr1::catalog::SimulatorCatalog catalog;
    ASSERT_TRUE(catalog.LoadCommandsFile(tmpDir / "Commands.txt"));
    ASSERT_TRUE(catalog.LoadDataRefsFile(tmpDir / "DataRefs.txt"));

    EXPECT_EQ(catalog.CommandCount(), 2u);
    EXPECT_EQ(catalog.DataRefCount(), 2u);

    auto cmdHits = catalog.SearchCommands("heading");
    ASSERT_EQ(cmdHits.size(), 1u);
    EXPECT_EQ(cmdHits[0].path, "sim/autopilot/heading_sync");

    auto writableHits = catalog.SearchDataRefs("indicated_airspeed", 10, true);
    EXPECT_TRUE(writableHits.empty());

    auto allHits = catalog.SearchDataRefs("", 10, false);
    ASSERT_EQ(allHits.size(), 2u);
    EXPECT_EQ(allHits[0].path, "sim/cockpit/autopilot/heading_mag");
    EXPECT_EQ(allHits[1].path, "sim/flightmodel/position/indicated_airspeed");
    EXPECT_FALSE(allHits[1].writable);

    fs::remove_all(tmpDir);
}

TEST(WebApiCommandFetcherTest, ParseHttpResponseBodyValidatesStatusAndHeaders) {
    using ifr1::catalog::WebApiCommandFetcher;

    EXPECT_FALSE(WebApiCommandFetcher::ParseHttpResponseBody("HTTP/1.1 2000 Weird\r\n\r\n{}").has_value());
    EXPECT_EQ(WebApiCommandFetcher::ParseHttpResponseBody(
                  "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}"),
              "{}");
    EXPECT_EQ(WebApiCommandFetcher::ParseHttpResponseBody(
                  "HTTP/1.1 200 OK\r\nX-Note: transfer-encoding: foo\r\nX-Other: chunked\r\n\r\n{\"a\":1}"),
              "{\"a\":1}");
    EXPECT_EQ(WebApiCommandFetcher::ParseHttpResponseBody(
                  "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\n{}\r\n0\r\n\r\n"),
              "{}");
}
