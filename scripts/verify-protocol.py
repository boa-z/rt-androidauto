#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compare the bounded schema against pinned upstream Python protobuf types.

This is an independent schema oracle, supplementary to the C/nanopb tests.
It does not establish phone interoperability or validate untested messages.
"""
import argparse
import importlib
from pathlib import Path
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--upstream", type=Path, required=True)
parser.add_argument("--legacy-aasdk", type=Path)
parser.add_argument("--trace", type=Path)
parser.add_argument("--output", type=Path, default=root / "build/protocol-oracle")
args = parser.parse_args()
sha = subprocess.check_output(["git", "-C", str(args.upstream), "rev-parse", "HEAD"], text=True).strip()
if sha != "61eab61c5f9968154ff1a80faa8c0a427b208479":
    raise SystemExit("Expected the reviewed Open Android Auto SHA; got " + sha)
files = set()
def collect(name):
    if name in files:
        return
    files.add(name)
    text = (args.upstream / name).read_text(encoding="utf-8")
    for dependency in re.findall(r'^import\s+"([^"]+)"', text, re.M):
        collect(dependency)

for name in ["control/ServiceDiscoveryResponseMessage", "control/ChannelOpenRequestMessage", "audio/AudioConfigData",
             "av/AVChannelSetupRequestMessage", "av/AVChannelStartIndicationMessage",
             "video/VideoFocusIndicationMessage",
             "input/TouchEventData", "video/VideoConfigData", "mic/MicrophoneOpenResponse",
             "navigation/NavigationFocusRequestMessage", "navigation/NavigationFocusResponseMessage",
             "control/VoiceSessionRequestMessage", "control/BatteryStatusMessage",
             "control/CallAvailabilityMessage", "input/InputBindingRequestMessage",
             "input/InputChannelConfigData", "input/RelativeInputEventData",
             "media/MediaPlaybackStatusMessage", "media/MediaPlaybackMetadataMessage",
             "control/ChannelDescriptorData", "phone/PhoneStatusMessage",
             "phone/PhoneStatusInputMessage", "navigation/NavigationStateMessage",
             "navigation/NavigationNotificationMessage", "navigation/NavigationTurnEventMessage",
             "navigation/InstrumentClusterMessages", "wifi/WifiStartRequestMessage",
             "wifi/WifiSecurityResponseMessage", "wifi/WifiInfoRequestMessage",
             "wifi/WifiConnectStatusMessage", "wifi/WifiStartResponseMessage",
             "wifi/WifiPingMessage", "wifi/WifiConnectionRejectionMessage",
             "wifi/WifiVersionRequestMessage", "wifi/WifiVersionResponseMessage",
             "sensor/SensorEventIndicationMessage"]:
    collect("oaa/" + name + ".proto")
args.output.mkdir(parents=True, exist_ok=True)
subprocess.run([sys.executable, "-m", "grpc_tools.protoc", "-I", str(args.upstream),
                "--python_out=" + str(args.output), *sorted(files)], check=True)
subprocess.run([sys.executable, "-m", "grpc_tools.protoc", "-I", str(root / "proto"),
                "--python_out=" + str(args.output), str(root / "proto/aap.proto")], check=True)
sys.path.insert(0, str(args.output.resolve()))
ours = importlib.import_module("aap_pb2")
def upstream(name, cls):
    return getattr(importlib.import_module("oaa." + name + "_pb2"), cls)

pairs = [
    (ours.ChannelOpen(priority=-13, channel_id=197), upstream("control.ChannelOpenRequestMessage", "ChannelOpenRequest")(priority=-13, channel_id=197)),
    (ours.AudioConfig(sample_rate=48000, bit_depth=16, channel_count=2), upstream("audio.AudioConfigData", "AudioConfig")(sample_rate=48000, bit_depth=16, channel_count=2)),
    (ours.SetupRequest(codec=3), upstream("av.AVChannelSetupRequestMessage", "AVChannelSetupRequest")(media_codec_type=3)),
    (ours.Start(session=42, config=0), upstream("av.AVChannelStartIndicationMessage", "AVChannelStartIndication")(session=42, config=0)),
    (ours.VideoFocus(focus=2, unrequested=True), upstream("video.VideoFocusIndicationMessage", "VideoFocusIndication")(focus_mode="NATIVE", unrequested=True)),
    (ours.VideoFocus(focus=1, unrequested=True), upstream("video.VideoFocusIndicationMessage", "VideoFocusIndication")(focus_mode="PROJECTED", unrequested=True)),
    (ours.TouchLocation(x=256, y=60, pointer_id=0), upstream("input.TouchLocationData", "TouchLocation")(x=256, y=60, pointer_id=0)),
    (ours.MicStatusResponse(status=0, session_id=7), upstream("mic.MicrophoneOpenResponse", "MicrophoneOpenResponse")(status=0, session_config=7)),
    (ours.VideoConfig(video_resolution=2, video_fps=1, margin_width=512, margin_height=120, dpi=160), upstream("video.VideoConfigData", "VideoConfig")(video_resolution=2, video_fps=1, margin_width=512, margin_height=120, dpi=160)),
    (ours.NavigationFocus(type=2), upstream("navigation.NavigationFocusRequestMessage", "NavigationFocusRequest")(type=2)),
    (ours.NavigationFocus(type=1), upstream("navigation.NavigationFocusResponseMessage", "NavigationFocusResponse")(type=1)),
    (ours.VoiceSession(session_type=1), upstream("control.VoiceSessionRequestMessage", "VoiceSessionRequest")(session_type=1)),
    (ours.BatteryStatus(battery_level=0, time_remaining_s=60, critical_battery=True), upstream("control.BatteryStatusMessage", "BatteryStatusNotification")(battery_level=0, time_remaining_s=60, critical_battery=True)),
    (ours.CallAvailability(call_available=False), upstream("control.CallAvailabilityMessage", "CallAvailabilityStatus")(call_available=False)),
    (ours.Binding(keycodes=[4, 22, 85, 65536]), upstream("input.InputBindingRequestMessage", "InputBindingRequest")(keycodes=[4, 22, 85, 65536])),
    (ours.InputChannel(keycodes=[4, 22, 85, 65536]), upstream("input.InputChannelConfigData", "InputChannelConfig")(supported_keycodes=[4, 22, 85, 65536])),
    (ours.RelativeInput(scan_code=65536, delta=-3), upstream("input.RelativeInputEventData", "RelativeInputEvent")(scan_code=65536, delta=-3)),
    (ours.MediaStatus(state=2, source_app="YouTube Music", position_seconds=80, shuffle=False, repeat=False, repeat_one=False), upstream("media.MediaPlaybackStatusMessage", "MediaPlaybackStatus")(playback_state=2, source_app="YouTube Music", position_seconds=80, shuffle=False, repeat=False, repeat_one=False)),
    (ours.MediaMetadata(title="", artist="音乐家", album="Album"), upstream("media.MediaPlaybackMetadataMessage", "MediaPlaybackMetadata")(title="", artist="音乐家", album="Album")),
    (ours.Channel(channel_id=155, media_info=ours.Empty()), upstream("control.ChannelDescriptorData", "ChannelDescriptor")(channel_id=155, media_info_channel=upstream("media.MediaChannelData", "MediaInfoChannel")())),
]
locations = [dict(x=250, y=60, pointer_id=7), dict(x=380, y=95, pointer_id=42)]
for action, index, upstream_action in [(5, 1, "POINTER_DOWN"), (6, 0, "POINTER_UP")]:
    pairs.append((ours.TouchEvent(locations=locations, action_index=index, action=action),
                  upstream("input.TouchEventData", "TouchEvent")(touch_location=locations,
                      action_index=index, touch_action=upstream_action)))
phone_module = "phone.PhoneStatusMessage"
five_locations = [dict(x=15*index, y=80+index, pointer_id=40-index) for index in range(5)]
pairs.append((ours.TouchEvent(locations=five_locations, action_index=3, action=6),
              upstream("input.TouchEventData", "TouchEvent")(touch_location=five_locations,
                  action_index=3, touch_action="POINTER_UP")))
nav_module = "navigation.NavigationNotificationMessage"
distance_module = "navigation.NavigationTurnEventMessage"
pairs += [
    (ours.Channel(channel_id=163, navigation=ours.NavigationChannel(minimum_interval_ms=1500, type=1)), upstream("control.ChannelDescriptorData", "ChannelDescriptor")(channel_id=163, navigation_channel=upstream("navigation.NavigationChannelData", "NavigationChannel")(minimum_interval_ms=1500, type=1))),
    (ours.Channel(channel_id=229, phone=ours.Empty()), upstream("control.ChannelDescriptorData", "ChannelDescriptor")(channel_id=229, phone_status_channel=upstream("control.ChannelDescriptorData", "PhoneStatusChannel")())),
    (ours.PhoneStatus(calls=[ours.PhoneCall(state=4, duration_seconds=0, number="+123", display_name="")], signal_strength=0), upstream(phone_module, "PhoneStatusUpdate")(calls=[upstream(phone_module, "PhoneCall")(call_state=4, call_duration_seconds=0, phone_number="+123", display_name="")], signal_strength=0)),
    (ours.PhoneInput(input_type=ours.PhoneInputType(action=7), caller_id="", display_name="Caller"), upstream("phone.PhoneStatusInputMessage", "PhoneStatusInput")(input_type=upstream("phone.PhoneStatusInputMessage", "PhoneInputType")(action=7), caller_id="", display_name="Caller")),
    (ours.NavigationState(state=3), upstream("navigation.NavigationStateMessage", "NavigationState")(state=3)),
    (ours.NavigationNotification(steps=[ours.NavStep(maneuver=ours.NavManeuver(type=7, exit_number=0, turn_angle=-90), instruction=ours.NavText(text="Turn left"), lanes=[ours.NavLane(directions=[ours.NavDirection(shape=4, recommended=False), ours.NavDirection()])], road_info=ours.NavRoadInfo(road_names=["Road"]))], destinations=[ours.NavDestination(address="", charging_station=ours.NavChargingStation(connector_count=2, available_count=0, max_power_kw=50))]),
     upstream(nav_module, "NavigationNotification")(steps=[upstream(nav_module, "NavigationStep")(maneuver=upstream(nav_module, "NavigationManeuver")(type=7, roundabout_exit_number=0, roundabout_turn_angle=-90), instruction=upstream(nav_module, "NavigationText")(text="Turn left"), lanes=[upstream(nav_module, "NavigationLane")(directions=[upstream(nav_module, "NavigationLaneDirection")(shape=4, is_recommended=False), upstream(nav_module, "NavigationLaneDirection")()])], road_info=upstream(nav_module, "NavigationRoadInfo")(road_names=["Road"]))], destinations=[upstream(nav_module, "NavigationDestination")(address="", charging_station=upstream(nav_module, "ChargingStationDetails")(connector_count=2, available_count=0, max_power_kw=50))])),
    (ours.NavigationPosition(step_distance=ours.NavStepDistance(distance=ours.NavDistance(value=0, display_text="0", unit=1), time_to_step_seconds=5000000000), destinations=[ours.NavDestinationDistance(estimated_time_of_arrival="12:30", time_to_arrival_seconds=5000000001)], current_road=ours.NavText(text="")),
     upstream(distance_module, "NavigationNextTurnDistanceEvent")(step_distance=upstream(distance_module, "NavigationStepDistance")(distance=upstream(distance_module, "NavigationTurnDistance")(distance_value=0, display_text="0", distance_unit=1), time_to_step_seconds=5000000000), destination_distances=[upstream(distance_module, "DestinationDistance")(estimated_time_of_arrival="12:30", time_to_arrival_seconds=5000000001)], current_road=upstream(nav_module, "NavigationText")(text=""))),
    (ours.NavigationTurn(road_name="Road", maneuver_type=7, turn_direction=1, distance_meters=0, distance_unit=1), upstream(distance_module, "NavigationTurnEvent")(road_name="Road", maneuver_type=7, turn_direction=1, distance_meters=0, distance_unit=1)),
    (ours.Empty(), upstream("navigation.InstrumentClusterMessages", "InstrumentClusterStart")()),
    (ours.Empty(), upstream("navigation.InstrumentClusterMessages", "InstrumentClusterStop")()),
]
pairs += [
    (ours.WifiStart(address="192.168.43.1", port=5288), upstream("wifi.WifiStartRequestMessage", "WifiStartRequest")(ip_address="192.168.43.1", port=5288)),
    (ours.SensorEvent(location=[ours.Location(latitude=-310000000, longitude=1200000000, accuracy=0, altitude=-120, speed=0, bearing=123000000)], speed=[ours.Speed(speed=12400)]),
     upstream("sensor.SensorEventIndicationMessage", "SensorEventIndication")(gps_location=[dict(latitude=-310000000, longitude=1200000000, accuracy=0, altitude=-120, speed=0, bearing=123000000)], speed=[dict(speed=12400)])),
    (ours.WifiInfoRequest(), upstream("wifi.WifiInfoRequestMessage", "WifiInfoRequest")()),
    (ours.WifiVersionRequest(major=6, minor=0, frequency_mhz=5180), upstream("wifi.WifiVersionRequestMessage", "WifiVersionRequest")(major_version=6, minor_version=0, supported_channels=[5180])),
    (ours.WifiVersionResponse(major=6, minor=0, status=-1), upstream("wifi.WifiVersionResponseMessage", "WifiVersionResponse")(major_version=6, minor_version=0, version_status=-1)),
    (ours.WifiCredentials(ssid="AA-test", key="12345678", bssid="02:11:22:33:44:55", security=8, access_point_type=1), upstream("wifi.WifiSecurityResponseMessage", "WifiSecurityResponse")(ssid="AA-test", key="12345678", bssid="02:11:22:33:44:55", security_mode=8, access_point_type=1)),
    (ours.WifiConnectStatus(state=-1, text="failed"), upstream("wifi.WifiConnectStatusMessage", "WifiConnectStatus")(state=-1, status_text="failed")),
    (ours.WifiStartResponse(address="192.168.43.1", port=5288, status=1), upstream("wifi.WifiStartResponseMessage", "WifiStartResponse")(ip_address="192.168.43.1", port=5288, status=1)),
    (ours.WifiPing(timestamp=5000000001), upstream("wifi.WifiPingMessage", "WifiPingRequest")(timestamp_ns=5000000001)),
    (ours.WifiRejection(reason=0), upstream("wifi.WifiConnectionRejectionMessage", "WifiConnectionRejection")(reason=0)),
]
for a, b in pairs:
    assert a.SerializeToString() == b.SerializeToString(), (a, b)
    b.ParseFromString(a.SerializeToString())
    a.ParseFromString(b.SerializeToString())
    assert a.IsInitialized() and b.IsInitialized()
print("upstream protobuf interoperability: PASS (" + str(len(pairs)) + " message fixtures, SHA " + sha + ")")

response = upstream("control.ServiceDiscoveryResponseMessage", "ServiceDiscoveryResponse")
legacy = None
if args.legacy_aasdk:
    revision = subprocess.check_output(["git", "-C", str(args.legacy_aasdk), "rev-parse", "HEAD"], text=True).strip()
    if revision != "046b3b381595509d0939fa84b14a90978f46ff63":
        raise SystemExit("Unexpected f1xpl/aasdk revision " + revision)
    directory = args.legacy_aasdk / "aasdk_proto"
    subprocess.run([sys.executable, "-m", "grpc_tools.protoc", "-I", str(directory),
                    "--python_out=" + str(args.output), *sorted(directory.glob("*.proto"))], check=True)
    legacy = importlib.import_module("ServiceDiscoveryResponseMessage_pb2").ServiceDiscoveryResponse

def check_discovery(raw, modern):
    message = response.FromString(raw)
    assert message.IsInitialized() and message.channels
    channels = {entry.channel_id: entry for entry in message.channels}
    assert len(channels) == len(message.channels) and all(0 < key <= 255 for key in channels)
    assert all(len(entry.ListFields()) == 2 for entry in channels.values())
    video = channels[1].av_channel
    assert video.stream_type == 3 and len(video.video_configs) == 1
    config = video.video_configs[0]
    if modern:
        assert message.HasField('driver_position') and message.driver_position == 0
        assert message.HasField('session_configuration') and message.session_configuration == 0
        assert message.headunit_info.head_unit_make == message.headunit_manufacturer
        assert message.headunit_info.head_unit_model == message.headunit_model
        assert message.headunit_info.head_unit_software_version == message.sw_version
        assert message.display_name == message.head_unit_name
        assert video.HasField('display_id') and video.display_id == 0
        assert video.HasField('display_type') and video.display_type == 0
        assert config.codec == 3 and config.video_fps == 2
    if 4 in channels:
        inputs = channels[4].input_channel
        if modern:
            assert inputs.HasField('display_id') and inputs.display_id == video.display_id
        touch, = inputs.touch_screen_configs
        assert (touch.width, touch.height) == {1: (800, 480), 2: (1280, 720)}[config.video_resolution]
    if 9 in channels:
        assert [item.sensor_type for item in channels[9].sensor_channel.sensors] == [10, 13]
    for channel, kind in ((5, 3), (6, 2), (7, 1)):
        if channel in channels:
            audio = channels[channel].av_channel
            assert audio.stream_type == 1 and audio.audio_type == kind
            pcm, = audio.audio_configs
            assert (pcm.sample_rate, pcm.bit_depth, pcm.channel_count) == ((48000, 16, 2) if kind == 3 else (16000, 16, 1))
    if 8 in channels:
        mic = channels[8].av_input_channel
        assert mic.stream_type == 1 and mic.audio_config.sample_rate == 16000
    if legacy:
        old = legacy.FromString(raw)
        assert [item.channel_id for item in old.channels] == list(channels)
        old_video = old.channels[0].av_channel.video_configs[0]
        assert old_video.video_resolution == config.video_resolution
        assert old_video.video_fps == config.video_fps
        if modern:
            assert old_video.DESCRIPTOR.fields_by_name['video_fps'].enum_type.values_by_number[2].name == '_60'
            assert config.DESCRIPTOR.fields_by_name['video_fps'].enum_type.values_by_number[2].name == '_30'
    message.DiscardUnknownFields()
    assert message.SerializeToString(deterministic=True) == raw
    return message

for profile, ids in [('116', [1]), ('142', [1, 4, 2, 3]), ('156', [1, 4, 9, 2, 3]),
                     ('main', [1, 4, 9, 2, 3]), ('285', [1, 5, 6, 7, 4, 9, 2, 3]),
                     ('mic', [1, 5, 6, 7, 8, 4, 9, 2, 3]), ('identity', [1, 5, 6, 7, 4, 9, 2, 3]),
                     ('compat', [1, 5, 6, 7, 8, 4, 9, 2, 3])]:
    body = bytes.fromhex((root / 'tests/data' / f'discovery-{profile}.hex').read_text())
    if profile.isdigit():
        assert len(body) + 4 + 5 + 8 + 16 + 2 == int(profile)
    decoded = check_discovery(body, profile in ('main', '285', 'mic', 'identity', 'compat'))
    if profile in ('identity', 'compat'):
        info = decoded.headunit_info
        assert info.make == decoded.head_unit_name
        assert info.model == decoded.car_model == 'Development board'
        assert info.year == decoded.car_year == '2026'
        assert info.vehicle_id == decoded.car_serial == 'Luban-Lab-01'
        assert info.head_unit_software_build == decoded.sw_build == 'dev'
        assert decoded.HasField('can_play_native_media_during_vr') and not decoded.can_play_native_media_during_vr
    assert [item.channel_id for item in decoded.channels] == ids
    if profile in ('mic', 'compat'):
        del decoded.channels[4]
        reference = '285' if profile == 'mic' else 'identity'
        expected = bytes.fromhex((root / 'tests/data' / f'discovery-{reference}.hex').read_text())
        assert decoded.SerializeToString(deterministic=True) == expected
    print(f'discovery {profile} PASS body={len(body)} channels={ids}')
if args.trace:
    samples = re.findall(r'AA SDP hex=([0-9a-fA-F]+)', args.trace.read_text(errors='replace'))
    if not samples:
        raise SystemExit('No AA SDP hex line in trace')
    for sample in samples:
        print(check_discovery(bytes.fromhex(sample), True))
