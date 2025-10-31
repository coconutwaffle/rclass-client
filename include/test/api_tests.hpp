#pragma once

#include "room/room_client.hpp"
#include "track_manager/LocalTrackManager.hpp"
#include "qt/raw_frame.hpp"
#include <string>

// Test functions
using namespace rclass;
int test_raw_frame();
void RunClassRoomAttendanceTest(RoomClient& client);
void TestChat(RoomClient& client, const std::string& roomId);
void TestGroups(RoomClient& client);
void TestMediaProduction(RoomClient& client, LocalTrackManager& tm);
void TestLogging(RoomClient& client);
void run_eye_detection(double snapshot_interval = 5.0);
int socket_test();