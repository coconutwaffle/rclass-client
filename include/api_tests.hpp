#pragma once

#include "room_client.hpp"
#include "LocalTrackManager.hpp"
#include "raw_frame.hpp"
#include <string>

// Test functions
using namespace rclass;
int test_raw_frame();
void RunClassRoomAttendanceTest(RoomClient& client);
void TestChat(RoomClient& client, const std::string& roomId);
void TestGroups(RoomClient& client);
void TestMediaProduction(RoomClient& client, LocalTrackManager& tm);
void TestLogging(RoomClient& client);
