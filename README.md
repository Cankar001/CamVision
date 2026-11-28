# CamVision

CamVision is an open source security camera system for the home network. Cameras (a PC with a webcam, a Raspberry Pi with a USB camera) send their pictures to a server. The server keeps the last minutes of every camera in memory, records video, recognizes faces and shows everything on displays and in a web UI. It is written in C++17 with OpenCV and runs on Windows and Linux (including the Raspberry Pi).

# Features

**Cameras and displays**
- **Camera client** (`CamClient`): captures a camera, compresses the pictures as JPEG and sends them to the server. It can run without a window (headless), full screen, with a frame rate limit and a smaller picture size for weak devices or slow Wi-Fi.
- **Display client** (`CamDisplay`): shows the live pictures of all cameras (or one) full screen on a connected monitor, with the faces marked. Several Raspberry Pis can be placed in different rooms, each with its own role: a camera or a display.
- **Secure by default:** every device has its own key. The connections are authenticated and encrypted, and a device without a valid key cannot connect (see Security).

**Server**
- **Buffer:** the last N minutes of every camera are kept in memory (a ring buffer), so a camera needs no large disk.
- **Save on demand:** save the buffer of one or all cameras as a video file at any time, from the command line, a key, the web UI or the remote control.
- **Scheduled recording:** record continuously at fixed times (for example every night, or while you are on vacation), with automatic cleanup of old videos by age and by disk size.
- **Face detection and recognition:** finds the faces in the pictures and recognizes the people you added. The boxes and names are drawn into the live pictures and into saved videos.
- **Unknown person alerts:** when an unknown person is seen, the server can save the last minutes automatically, store a snapshot, and send an email with the picture.
- **Remote control:** a WebSocket with JSON commands for scripts, home automation and the web UI.

**Web UI** (`CamWeb` and `CamWebBackend`)
- Login, overview of cameras, displays and devices, **live view** of every camera, saving videos with one click, a list of the recordings with download, adding and removing device keys, and the settings of the connection to the server. It is hosted on your own machine behind a reverse proxy (see [HOSTING.md](HOSTING.md)).

**Operation**
- **Self-updater:** ship new camera client builds to all devices by dropping them into a folder on the update server. The updates are signed, and the server rebuilds the update by itself when the folder changes (see Updater).
- **Configuration** with simple settings files and command line arguments, `--help` in the server, the camera client and the display.
- **Tests** for the shared code and the server, run on Windows and Linux in GitHub Actions.

# Getting started

Windows (Visual Studio 2022) and Linux (including the Raspberry Pi) are supported. The project files are generated with premake5, the generated files are not part of the repository.

## Windows

```shell
git clone https://github.com/Cankar001/CamVision && cd CamVision
python Setup.py
```

`Setup.py` fetches the large files from git lfs (the bundled OpenCV 4.14 for Windows), and generates `CamVision.sln` for Visual Studio 2022. Open it, select `Debug` or `Release` with `x64` and build the solution.

**Where everything is built:** all programs and libraries of all projects go into the same folder, `bin/Debug` or `bin/Release` in the root of the repository, and all intermediate files into `bin-obj/Debug` or `bin-obj/Release` (one sub folder per project). For a clean build, delete the two folders `bin` and `bin-obj`. The programs find their project folder (`CamServer`, `CamClient`, ... with `server.cfg`, `client.cfg`, the models, the known faces) on their own, so they can be started from anywhere. Visual Studio uses the project folder as the working directory, too. The folder `bin/<Configuration>/CamClient-Package` is a copy of the camera client with the files it needs (`CamClient`, the OpenCV DLLs on Windows), this is what the update server ships to the cameras (see Updater).

## Linux (Debian, Ubuntu, Raspberry Pi OS)

This works on a normal PC (x86_64) as well as on a Raspberry Pi (32 or 64 bit ARM). Linux does not use the OpenCV files from the repository, it uses the OpenCV of the system. Everything is built on the machine, on which it will run.

### 1. Install the packages

```shell
sudo apt update
sudo apt install build-essential git python3 pkg-config libopencv-dev libssl-dev uuid-dev v4l-utils
```

- `build-essential`: compiler (GCC 9 or newer is required (Debian 11 "Bullseye" or newer, Ubuntu 20.04 or newer, Raspberry Pi OS Bullseye or newer), the project uses C++17 and std::filesystem) and `make`.
- `libopencv-dev`: OpenCV 4.x including its dependencies (GTK for the preview windows, Video4Linux for cameras). Check it with `pkg-config --modversion opencv4`, which must print a `4.x` version.
- `libssl-dev`: OpenSSL, used for the signatures of the updater.
- `uuid-dev`: only needed to build premake5 in step 2.
- `v4l-utils`: optional, lists the connected cameras.

### 2. Get premake5

The repository contains a premake5 for x86_64 Linux. `Setup.py` uses it automatically on x86_64 PCs, so you can skip this step there. **On ARM (Raspberry Pi) you have to build premake5 once yourself:**

```shell
git clone --recurse-submodules https://github.com/premake/premake-core.git
cd premake-core
make -f Bootstrap.mak linux
sudo install -m 755 bin/release/premake5 /usr/local/bin/premake5
cd ..
premake5 --version
```

This takes a few minutes on a Raspberry Pi. `Setup.py` always prefers a `premake5` found on the system.

### 3. Clone the repository and generate the makefiles

```shell
GIT_LFS_SKIP_SMUDGE=1 git clone https://github.com/Cankar001/CamVision
cd CamVision
python3 Setup.py
```

`GIT_LFS_SKIP_SMUDGE=1` only matters if git lfs is installed, it avoids downloading the Windows only OpenCV binaries (nearly 1 GB), which Linux does not need. `Setup.py` creates a `Makefile` in the main folder and in every project folder.

### 4. Build

```shell
make config=release -j2
```

- Use `-j2` on a Raspberry Pi 3 or other devices with 1 GB of RAM or less (more parallel compiler jobs can run out of memory). On a PC use `-j$(nproc)`.
- `config=debug` creates a debug build instead.
- To build a single program, name it: `make config=release CamClient` (`CamServer`, `CamDisplay`, `UpdateClient` and `UpdateServer` work as well).
- All programs are created in the same folder, `bin/<Configuration>` in the root of the repository (`bin/Release/CamClient`, `bin/Release/CamServer`, ...), the intermediate files in `bin-obj/<Configuration>/<Project>`. To build from scratch, delete the folders `bin` and `bin-obj` (or run `make clean`).
- After pulling new changes that add or remove source files, run `python3 Setup.py` again, to regenerate the makefiles. To start from scratch: `make clean`.

### 5. Run

Every program makes its project folder (`CamClient`, `CamServer`, ...) its working directory when it starts, so it can be started from anywhere. The settings (`client.cfg`, `server.cfg`, ...) are in the project folder, next to the `.example` files.

Camera client (for example on the Raspberry Pi):

```shell
cp CamClient/client.cfg.example CamClient/client.cfg
nano CamClient/client.cfg          # set at least server_ip, and camera_index
bin/Release/CamClient
```

Server:

```shell
cp CamServer/server.cfg.example CamServer/server.cfg
bin/Release/CamServer
```

**Devices need a key:** the server only talks to cameras and displays, which have their own key (see [Security](#security)). Before a camera or a display can connect, add it on the computer of the server: `bin/Release/CamServer --add_device=camera --name="Front door"` prints the line `key = ...` for the `client.cfg` of the camera (for a display, use `--add_device=display` and `display.cfg`).

Notes for the camera client:

- **Camera index:** it is the number of the `/dev/videoN` device. Run `v4l2-ctl --list-devices` to see the cameras. A USB camera often shows up twice (`/dev/video0` for the image, `/dev/video1` for metadata), use the first one. The client logs `Camera N: using backend ...` when the camera works.
- **Permissions:** your user must be allowed to use the camera: `sudo usermod -aG video $USER`, then log out and in again (on Raspberry Pi OS the default user is already in this group).
- **No display (headless):** set `headless = true` in `client.cfg` for devices without a monitor, otherwise the client tries to open a preview window and needs a desktop session. Stop it with `Ctrl+C`, the client then disconnects cleanly.
- **Weak devices / slow Wi-Fi:** lower the load with `send_width = 640`, `max_fps = 15` and `jpeg_quality = 65` in `client.cfg`.
- **Raspberry Pi camera modules (CSI):** the client uses Video4Linux. Current Raspberry Pi OS versions drive CSI cameras with libcamera, which does not appear as a normal `/dev/videoN` device. USB cameras work directly, CSI cameras need the libcamera V4L2 compatibility layer (not covered here).

### Start the camera client automatically (systemd)

Create `/etc/systemd/system/camvision-client.service` (adjust the user and the paths):

```ini
[Unit]
Description=CamVision Camera client
After=network-online.target
Wants=network-online.target

[Service]
User=pi
WorkingDirectory=/home/pi/CamVision
ExecStart=/home/pi/CamVision/bin/Release/CamClient --headless
Restart=always
RestartSec=5

[Install]
WantedBy=multi-user.target
```

If you wish to start the client with a preview window, use this config:

```ini
[Unit]
Description=CamVision Camera Client
After=graphical.target network-online.target
Wants=network-online.target

[Service]
User=pi
WorkingDirectory=/home/pi/CamVision

# X11 window backend
Environment=DISPLAY=:0
Environment=XAUTHORITY=/home/pi/.Xauthority

# wayland window backend
Environment="XDG_RUNTIME_DIR=/run/user/1000"
Environment="WAYLAND_DISPLAY=wayland-0"
Environment="QT_QPA_PLATFORM=wayland"

ExecStart=/home/pi/CamVision/bin/Release/CamClient
Restart=always
RestartSec=5

[Install]
WantedBy=graphical.target
```

```shell
sudo systemctl daemon-reload
sudo systemctl enable --now camvision-client
journalctl -u camvision-client -f      # shows the log
```

### Troubleshooting

| Problem | Solution |
|---|---|
| `Package opencv4 was not found` | Install `libopencv-dev` (step 1). On very old systems the package is called `opencv` instead of `opencv4`, use a distribution with OpenCV 4. |
| `premake5: command not found` / `Setup.py` says no premake5 found | Build and install premake5 (step 2). |
| `fatal error: openssl/...: No such file` | Install `libssl-dev`. |
| `c++: internal compiler error: Killed` or the build freezes | Out of memory: use `make -j1` and/or add swap (`sudo dphys-swapfile swapoff && sudo nano /etc/dphys-swapfile`, set `CONF_SWAPSIZE=1024`, `sudo dphys-swapfile setup && sudo dphys-swapfile swapon`). |
| `Camera N: could not be opened ...` | Wrong `camera_index`, no permission for `/dev/videoN` (see above), or the camera is used by another program. |
| `Could not connect to server` | Check `server_ip` and `server_port`, the server must be running, and UDP on the server port must be allowed by the firewall of the server. |
| `Gtk-WARNING: cannot open display` | There is no desktop session. Set `headless = true` (client) or `preview = false` (server). |

# Security

Cameras and displays talk to the server over the network (UDP). Without protection, everybody in the network could connect a display and watch all cameras, or send pictures as a camera, and everybody who can see the network traffic could read the pictures. That is why the connections are **authenticated and encrypted**. It is turned on by default (`auth = true` in `server.cfg`).

**How you use it:** every camera and every display gets its own key. You make the keys on the computer of the server:

```shell
CamServer --add_device=camera --name="Front door"      # prints "key = ..." for client.cfg of this camera
CamServer --add_device=display --name="Living room"    # prints "key = ..." for display.cfg of this display
CamServer --list_devices                               # the devices (never the keys)
CamServer --remove_device="Front door"                 # a lost or stolen device: its key stops working
```

1. Run `CamServer --add_device=...` for every device. The keys are stored in `CamServer/devices.cfg`.
2. Copy the printed `key = ...` line into `client.cfg` (camera) or `display.cfg` (display) **on that device**. Do it over a safe way (typing it, a USB stick, `scp`), not by email or chat.
3. Start everything as usual. The server does not have to be restarted when devices are added or removed, it notices the change within seconds. A device, which is removed, is disconnected.

**What this protects against:** somebody in the same network (or on the way between the devices and the server) can neither read the pictures nor the messages, cannot change them, cannot record and replay them, and cannot connect as a camera or a display without a key. A key of a display cannot be used as a camera and the other way around, and a camera always has the name it was given with `--add_device` (it cannot pretend to be another camera). A message without a valid key gets no answer at all.

**How it works:** the key is never sent. A device says "hello" with the id of its key (a hash, which tells nothing about the key) and a random number, the server answers with a random number of its own. Both calculate two new keys (one for each direction) out of the device key and the two random numbers, so every connection has its own keys, and recorded messages of an earlier connection are useless. All messages are then sealed with AES-256-GCM (encryption and a signature in one, from Windows CNG and from OpenSSL, nothing is implemented by hand), with a counter that makes every message unique, and the server only accepts every counter once. Only the real server knows the key, so an answer which opens proves that the server is the real one, too. A device, which connects, only replaces its old connection, after it proved with a message that it knows the key (somebody who sends a "hello" in the name of a device cannot cut it off).

**Limits:**
- It does not hide *that* there is a connection, and its size and timing (how many pictures per second).
- The key of a device is stored as text on the device, and in `devices.cfg` on the server. Whoever gets the key (or the file) can pretend to be this device, until it is removed. There is no automatic renewal of keys. A recorded connection can be read later by somebody who gets the key afterwards (there is no forward secrecy).
- The recordings and the known faces on the server are not encrypted on the disk, the emails go as the mail server allows it.
- The updater has its own protection (the updates are signed, see Updater), its messages are not encrypted (the updates are not secret).
- Somebody who can flood the network can disturb the connections, as always with UDP.
- `auth = false` in `server.cfg` turns it all off (everybody can connect, nothing is encrypted), for a trusted network, and for programs without keys. A camera or display **without** a key does not work with a server which requires keys, and the other way around.

# Recordings

The server keeps the last `backup_minutes` (5 by default) of every camera in memory. You can save these minutes as a video file at any time, and you can record continuously at fixed times. The videos are AVI files (Motion JPEG): the pictures are written as they were received, without converting them again, so saving is fast and loses no quality. They play in VLC, Windows Media Player and most other players. Everything is stored in `recordings/<camera name>/` (`recordings_path`).

**Save the last minutes (on demand):**

- The `save` command of the remote control (WebSocket, see Remote control) saves the last minutes of all cameras or of one camera (arguments `camera`, `minutes`). More than `backup_minutes` cannot be saved. The web interface uses it for its Save button.
- The key **`R`** in a preview window of the server saves the last `record_default_minutes` of all cameras.
- With `record_on_unknown_person = true` the server saves a video of a camera automatically, when it sees an unknown person (needs the face recognition). The event is in the middle of the video: it starts `record_event_before_seconds` (default 40) before the event, taken from the buffer, and ends `record_event_after_seconds` (default 45) after it. The server waits for that time, so the file appears that many seconds after the alarm. If the person stays or comes back in the meantime, the video is made longer instead of a second one (at most `record_event_max_seconds`, default 180, after the first event). `backup_minutes` has to be larger than before + after. (`record_event_minutes` of older versions is not used anymore.)
- The `status` command of the remote control shows what is buffered, and `stop` stops the server properly.

**Record at fixed times (schedule):** `record_schedule` in `server.cfg` lists the times, at which everything is recorded continuously, for example `22:00-06:00` (every night), or `Mon-Fri 08:00-18:00; Sat,Sun 00:00-23:59`. A time range, which ends before it starts, goes over midnight. The local time of the server is used. `record_cameras` limits it to some cameras. A recording is split into files of `record_segment_minutes` (10 by default), because a file is only playable when it is finished.

**The disk:** old videos are deleted automatically, after `record_keep_days` days (14 by default) and when all videos together are larger than `record_max_gb` gigabytes (20 by default, the oldest ones first). Set them to 0 to keep everything, but then watch the disk: a camera produces around 4 to 10 GB per day. Stop the server with `Ctrl+C`, by stopping the service, or with the `stop` command of the remote control, so that the file, which is being written, is finished (otherwise the last file may not be playable).

# Remote control

> The web UI ([CamWeb](CamWeb) with its backend [CamWebBackend](CamWebBackend)) uses this remote control. How to host it: [HOSTING.md](HOSTING.md).

The server has a **WebSocket** for remote control. Over it, a program (a web page, a script, a phone app, a home automation) can control the server with JSON commands. The first command saves the buffer of one or all cameras to disk as a video file, more commands show what is going on and manage the devices.

**Setup:** it is on by default, on the port `45651`, and only reachable from the computer of the server (`websocket_port`, `websocket_bind` in `server.cfg`). Every program has to log in with a **token** first. It is made on the first start of the server, stored in `CamServer/websocket_token.txt` (ignored by git), and `CamServer --show_websocket_token` prints it. Whoever has the token controls the server.

**Try it** in the browser console (F12) of any page, or in Node.js 22 or newer:

```js
const ws = new WebSocket("ws://127.0.0.1:45651");
ws.onmessage = (e) => console.log(JSON.parse(e.data));
ws.onopen = () => {
  ws.send(JSON.stringify({ id: 1, cmd: "auth", args: { token: "PASTE THE TOKEN HERE" } }));
  ws.send(JSON.stringify({ id: 2, cmd: "save", args: { camera: "Front door", minutes: 3 } }));
};
```

**The messages** are JSON text. A request has a `cmd`, optional `args`, and an optional `id` (any JSON value), which comes back in the answer, so you can tell the answers apart. The answer is `{"id": 2, "ok": true, "result": {...}}`, or `{"id": 2, "ok": false, "error": "what went wrong"}`. The server answers every request, in the order of the requests. The first command must be `auth` (three wrong tokens end the connection, and a connection, which does not log in within 10 seconds, is closed). Messages can be up to 64 KB.

| Command | Arguments | What it does |
|---|---|---|
| `auth` | `token` | Logs in. |
| `ping` | | Answers `{"pong": true}`, to check the connection. |
| `help` | | Lists all commands with a description. |
| `save` | `camera` (name, empty or missing: **all** cameras), `minutes` (default `record_default_minutes`, at most `backup_minutes`), `label` (part of the file name, default `remote`) | **Stores the buffer (the last minutes) of one or all cameras to disk as a video file** (AVI, in `recordings/<camera>/`). The result lists the files: `{"saved": 2, "clips": [{"camera": "Front door", "ok": true, "frames": 1500, "file": "recordings/Front_door/20260101_120000_remote.avi", "absolute_path": "..."}]}`. |
| `status` | | The state of the server: cameras (with the buffered video), displays, recording settings, the number of devices. |
| `cameras` | | The connected cameras: name, address, buffered frames and seconds, when the camera was last heard of. |
| `displays` | | The connected displays. |
| `snapshot` | `camera` (name), `after` (frame number the caller already has), `faces` (default `true`) | The newest picture of a camera as a JPEG in Base64 (`{"camera": "Front door", "frame": 1234, "jpeg": "..."}`), as the displays get it: with the faces and the names of known people drawn into it (`faces: false` gives the plain picture; `face_on_displays = false` turns the drawing off). For live views (the web backend polls it). If there is no newer picture than `after`, the answer is `{"frame": 1234, "unchanged": true}` without a picture. |
| `recordings` | `limit` (default 50, at most 500) | The newest video files in the recordings folder, with size and time (seconds since 1970). |
| `devices` | | The cameras and displays with a key (name, role, key id, never the key). |
| `device_add` | `role` (`camera` or `display`), `name` | Makes a key for a new device and returns it (see Security). Only for programs on the computer of the server: the connection is not encrypted. |
| `device_remove` | `name` | Takes the key of a device away, it is disconnected. |
| `stop` | | Stops the server (the videos, which are being recorded, are finished first). |

New commands are added in `Server::RegisterCommands` (`CamServer/src/Server.cpp`): a name, a description and a function, which gets the arguments and fills the result. Everything of the protocol (the login, the answers, the errors) is done for them.

**Security:** the token is the only protection. The default (`127.0.0.1`) keeps the network out, and a web page in your browser cannot control the server without the token. With `websocket_bind = 0.0.0.0` the remote control is open to the network **without encryption** (the token and the answers can be read by others in the network): use it only in a network you trust, or put an SSH tunnel (`ssh -L 45651:127.0.0.1:45651 server`) or a TLS proxy in front of it. The keys of devices are never sent over the network (`device_add` only works from the same computer). `CamServer --record_now` (the control port) still works as before.

# Displays

A display is another computer (for example a Raspberry Pi with a screen), which shows the pictures of the cameras. It connects to the server like a camera client, but tells the server that it is a display: instead of sending frames it **receives** the frames of the cameras from the server, and shows them. This way the screen can be at a different place than the camera, and any number of displays can be set up in the house, each one showing all cameras or just one.

1. **Build** the `CamDisplay` program (like the others, see "Getting started"). On Linux it needs a desktop session for its window (the packages of the Linux setup are enough).
2. **Configure** it: copy [CamDisplay/display.cfg.example](CamDisplay/display.cfg.example) to `display.cfg` (in the same folder, `CamDisplay`) and set at least `server_ip` (the address of the computer, on which the server runs). The other settings are described in the example.
3. **Start** `CamDisplay`. Everything can also be given on the command line: `CamDisplay --server_ip=192.168.1.20 --camera="Front door"`.

- **What it shows:** all cameras next to each other in a grid (1 camera fills the screen, 2 are side by side, 4 are 2 x 2, ...), or only one camera, if `camera` is set. The name of every camera is written into its picture. A camera, which stopped sending, is shown as "no signal", and disappears after 30 seconds. While the display cannot reach the server, it says so on the screen, and it connects by itself as soon as the server is there (also after the server was restarted or the network was down).
- **Fullscreen:** the window always covers the whole screen, without a border or a title bar. **`Esc` shuts the display down** (`Q` does the same, `Ctrl+C` in the terminal too).
- **Screen on with movement (auto mode):** set `screen_mode = auto` in `display.cfg`. The display then switches its screen off itself after `screen_timeout` seconds (60) without movement, and switches it on again as soon as movement is seen. The movement is detected **by the server** (`motion = true` in `server.cfg`, the default): it checks the pictures of all cameras `motion_fps` times per second, and while something moves it sends a wakeup to **all** connected displays **and all camera clients** (their screens). The cameras analyze nothing, so a Raspberry Pi 3 is enough. A touch on the screen wakes a display too. On Linux the screen is controlled with `xset` (or `vcgencmd` on older Raspberry Pi systems), and the sleep timers of the system are turned off; on Windows with the monitor power message. On Wayland set `screen_on_command` and `screen_off_command` (for example with `wlr-randr`). Without `screen_mode = auto` the display does not touch the screen. A camera client with a preview window (`fullscreen = true`, not `headless`) takes the same settings in `client.cfg`. The sensitivity is set with `motion_min_area` and `motion_pixel_threshold` in `server.cfg`. A change of the lighting (for example a lamp with its own motion sensor in front of a camera, or the day/night mode of a camera) is **not** counted as movement: it changes the brightness of the whole picture, which a person does not. Set with `motion_light_shift`, `motion_light_area` and `motion_light_settle_seconds`; the log says "Change of the lighting at the camera ...".
- **Network load:** the server sends the pictures to every display (compressed, like the cameras send them to the server), at most `max_fps` frames per second per camera. A weak device or Wi-Fi needs a lower value.
- **Test without a window:** `CamDisplay --save_snapshot=picture.jpg` does not open a window, but stores the first picture it would show in the file, and quits (add `--snapshot_min_cameras=2` to wait for two cameras). This is the quickest check, that the display reaches the server and receives pictures.
- **Autostart on a Raspberry Pi** (display started with the desktop): create `~/.config/autostart/camvision-display.desktop` with the content below (adjust the path), then restart the Pi.

```ini
[Desktop Entry]
Type=Application
Name=CamVision display
Path=/home/pi/CamVision
Exec=/home/pi/CamVision/bin/Release/CamDisplay
```

**Security:** the connection is not encrypted and not authenticated. Everybody, who can reach the server in the network, can connect a display and see all cameras. Use it only in a network you trust (the home network behind your router), and never open the port of the server to the internet.

# Face detection and recognition

The server can find faces in the camera feeds and recognize known people. It is off by default, and runs on the **server** (it analyzes the latest frame of every camera a few times per second, so the cameras stay lightweight). Faces are marked in the preview windows of the server **and on the displays** (green: known person, red: unknown person), and the log reports who is seen (once per person and camera every 30 seconds, optionally with a photo).

It uses the models YuNet (detection) and SFace (recognition) of OpenCV, no other library is needed. This needs **OpenCV 4.5.4 or newer** (the Windows build uses 4.14, on Linux check `pkg-config --modversion opencv4`). The processing runs on the CPU: use a **Release build** of the server, the Debug build is many times slower.

1. **Download the two model files** into `CamServer/models/` (links and sizes are in [CamServer/models/README.md](CamServer/models/README.md), about 37 MB together). The face detection works with the first file alone, the recognition needs both.
2. **Add the photos of the known people** into `CamServer/known_faces/`, one folder per person (see [CamServer/known_faces/README.md](CamServer/known_faces/README.md)). Photos can be added while the server is running.
3. **Turn it on:** `faces = true` in `server.cfg` (or `--faces=true`). The other settings are explained in [CamServer/server.cfg.example](CamServer/server.cfg.example).

**Faces on the displays:** the server draws the boxes and names into the pictures before it sends them to the displays, so every display shows the same as the preview of the server. The pictures keep their frame rate, the boxes are those of the latest analysis (up to `1 / face_fps` seconds old, and they disappear, if the analysis stops for 2 seconds). The server draws and compresses a picture once, even if several displays show it. This costs nothing noticeable in a Release build, but a lot in a Debug build. `face_on_displays = false` sends the plain pictures instead.

**Faces in saved videos:** when the buffer of a camera is saved (the `save` command of the remote control, the Save button of the web UI, an unknown person), the server draws the same boxes and names into the frames. The analysis runs `face_fps` times per second, so every frame gets the result of the analysis that is nearest to it in time (not more than 1.5 seconds away; frames without a face stay as they are). The frames with a face are decoded and compressed again (JPEG quality 85, on all processor cores), so saving takes longer: about 15 seconds for one minute of video on a normal computer. `face_on_saved_clips = false` saves the pictures of the camera as they are. The recording on a schedule (`record_schedule`) is not affected: it writes the frames as they arrive.

**Fewer false alarms:** a detection has to pass several filters before it counts as a face and can be reported as an unknown person. All of them are settings in `server.cfg` (see `server.cfg.example`):
- `face_score_threshold` (default 0.8): the confidence of the detector. At 0.7 tires, door frames and lamps are sometimes taken for faces.
- `face_min_size`, `face_min_detect_size`, `face_min_aspect`, `face_max_aspect`, `face_check_landmarks`: too small, wrongly shaped detections, and those whose eyes, nose and mouth are not where they belong, are dropped.
- `face_confirm_frames` / `face_confirm_window`: a face must be seen in 3 of the last 5 analyses at the same place. Boxes appear after about a second, and one-picture flickers are gone.
- `face_static_seconds`: a "face", which does not move for 10 minutes, is part of the scene and ignored until it moves.
- `face_uncertain_similarity`, `face_reliable_size`, `face_reliable_score`: a small or unsure face, which is almost (but not quite) a known person, is shown in orange as "uncertain" and only logged, with no email.
- `face_enroll_min_score`, `face_enroll_min_size`, `face_recommended_photos`: photos of known people must show a large, sharp face (the log says which photos are not used), and a person with fewer than 3 photos gets a warning.
- `face_debug_crops = true` stores a crop of every face, which causes an unknown person alarm, with similarity, score and size in the file name. Use it for a few days to see what is reported wrongly and which setting to change.

**Check the setup without a camera:** `CamServer --face_test=photo.jpg` analyzes one photo, prints the faces it finds (and who they are), lists the detections the filters dropped (with the reason), and stores `photo.jpg.faces.jpg` with the faces marked. Relative paths, like the photo, are relative to the `CamServer` folder, the working directory of the server. A face, which is not recognized, shows the best similarity and the needed value, so `face_match_threshold` can be tuned.

The accuracy is good for frontal faces in decent light. It is a convenience feature, not a security system: do not use it to grant access to anything. Photos of people and the recognition results are personal data, handle them according to the laws, which apply to you (in the EU the GDPR).

## Emails

The server can send an email when something happens, which you want to know about:

- **An unknown person was seen:** the face recognition saw a person, who matches nobody of the known people. The email has the picture, in which the face is marked.
- **A camera went offline:** a camera stopped sending (it vanished without a goodbye: power, network or the program crashed), and when it is connected again, you get "back online". A camera, which is shut down properly, is not reported. This does not need the face analysis.

**One email instead of many:** the events are collected and sent together. The first event starts a collection window (`email_collect_seconds`, 10 seconds by default), and everything that happens in this time goes into ONE email: somebody walking past two cameras, or a power cut, which takes several cameras offline, result in one email with a list, and the pictures of the different cameras come first (up to `email_max_attachments`). Between two emails at least `email_min_interval` seconds (60 by default) pass. Events in between are not lost, they are sent together with the next email.

**Prefer one email per event?** Set `email_batch = false`: every event is then sent as an email of its own. The emails are still spaced by `email_min_interval`, an event in the meantime waits for its turn (it is not dropped), so set `email_min_interval = 0` as well, if you want every email immediately.

1. **Prerequisites:** for unknown people the face recognition must run (`faces = true`, both models, at least one known person), and **curl** must be installed. curl is part of Windows 10 and 11 already, on Linux install it with `sudo apt install curl`. The server uses curl to talk to the mail server (it takes care of the encryption and the login).
2. **Settings:** copy the `email_*` settings of [CamServer/server.cfg.example](CamServer/server.cfg.example) into your `server.cfg` and fill in the mail server of your email provider: server, port, security (`starttls` for port 587, `ssl` for port 465), login, sender and recipients. Gmail, Outlook and others require an *app password* for programs like this, which you create in the security settings of your account.
3. **Check it:** `CamServer --email_test` sends a test email with these settings and quits. If something is wrong, it says what (wrong password, server not reachable, certificate not trusted, ...).
4. Set `email = true`.

**The password:** a password in `server.cfg` can be read by everybody, who can read that file. The safer way is to leave `email_password` empty and set the environment variable `CAMVISION_EMAIL_PASSWORD` for the server instead (it overrides the setting). While an email is sent, the login data is written into a temporary file, which only the current user can read and which is deleted right afterwards (it is never passed on the command line, where other users could see it). The connection to the mail server is encrypted and the certificate is checked, unless you turn that off.

The emails are sent in the background, a slow mail server does not slow down the face analysis. If sending fails, the reason is written to the log (the unknown person is logged in any case).

# Configuration

The camera client and the server are configured with a simple settings file and/or command line arguments. Command line arguments override the file, for example `./CamClient --camera_index=2 --max_fps=15`. Use `--config=path` to load a different file. Settings, which are not set, use their default values.

The complete list with explanations is in the example files, copy them and edit the copy:

- [CamClient/client.cfg.example](CamClient/client.cfg.example): server address and port, camera index and size, headless mode, JPEG quality and bandwidth tuning (`send_width`, `max_fps`).
- [CamServer/server.cfg.example](CamServer/server.cfg.example): port, minutes of video kept per camera, timeout for dead clients, preview windows, the device keys (`auth`, `devices_file`), the remote control (`websocket_port`, `websocket_bind`, `websocket_token`).

Every program reads its settings file (`client.cfg`, `server.cfg`, `display.cfg`, ...) from its project folder (`CamClient`, `CamServer`, ...). A CamClient, which was installed by the updater, runs in the folder it was installed to (`install_path`) and reads `client.cfg` from there.

## Updater

The update server ships new camera client builds to the devices:

1. Increase `CAM_VERSION` in `CamClient/src/CamVersion.h`, build the CamClient, and start the update server (`UpdateServer`). It packs all files from its `binary_path` folder into one update, signs it, and rebuilds it automatically, whenever something in that folder changes.
2. On every device, the update client (`UpdateClient`) is started first. It asks the update server for its version. If the version differs, it downloads the update, checks the signature, **stops a running CamClient** (it is asked to quit, so it says goodbye to the server, and killed after `camclient_stop_timeout` seconds, 15 by default, because its files are locked on Windows while it runs; on Windows the CamClient is asked through a stop request of its own, so this also works if it runs without a console, for example as a service), installs the update into its `install_path` folder, remembers the version, and starts the CamClient from there. If the CamClient is already running and no update is installed, no second one is started. If the update on the server is replaced while a client downloads it (the hot reload), the server tells the client, which starts again with the new update (up to 5 times), instead of failing with a signature error. As long as no update was installed yet, the CamClient from `fallback_path` (by default the build output of the machine) is started. If the server is not reachable or the signature is invalid, nothing is installed and the CamClient, which is already installed, is started anyway.

**Hot reloading:** the update server never has to be restarted to ship new binaries. It watches the `binary_path` folder, and you can change it in any way: replace single files, copy a new build over it, or exchange the whole folder (delete it, rename it, put a new one in its place). When the content changed and stayed the same for 3 seconds (so a running copy does not cause rebuilds in between), the server builds the new update on the side and replaces the old one only when it is complete and signed. Clients, which ask afterwards, get the new update. If the folder is missing or empty, a file is still locked by a running copy, or the build fails, the previous update stays available and the server tries again.

Clients only update to a **higher** version than the installed one, so every new set of binaries needs a new, higher version. A client never goes back to an older version (somebody could offer an old update with a known bug), so to **roll back**, publish the old binaries under a higher version number. The version is part of the signature (the server signs the version together with the file), so an old update cannot be offered under a newer version number. A client and a server of versions before this change do not work together (the signature is made differently): update the update server and the update clients together. The server takes the version from (in this order): the `version` setting, a `version.txt` in the binary folder (a number, shipped together with the binaries, so the folder can be exchanged on a server without any source code), or `CAM_VERSION` in `CamClient/src/CamVersion.h`. The server warns, if the files changed but the version did not. If the server is started before the binaries exist, it waits for them, and tells the clients meanwhile that they are up to date.

**Download speed:** the client keeps a window of 2048 pieces (2 MB) in flight and requests new pieces as soon as others arrive, so the speed adapts to the network (it does not flood a slow link, and it is fast on a fast one). It does not request a piece again for one second, and shows its progress once per second. The server limits the speed per client (`client_speed_limit_kb` in `update_server.cfg`, default 10000 KB/s, `0` = no limit). A 70 MB update takes about 12 seconds in a debug build on one machine, and about 10 seconds at the 10 MB/s limit on a real network. Lower the limit to protect a slow network or if many clients update at once.

**Checking for an update without installing it:** `UpdateClient --query-version` asks the update server for its version, prints just that number to the console and quits. Nothing else is printed (no log lines, no log file is written), and nothing is downloaded, installed, started or cleaned up. A program like the camera client can run it and compare the result with its own version:

```shell
UpdateClient --query-version              # prints e.g. 101
```

- Exit code `0`: the version was printed. Exit code `1`: the server did not answer (nothing on stdout, the reason is printed to stderr).
- If the server has no update to offer (it is empty or has no binaries yet), it answers with the client's own version, so "printed version differs from my version" always means that a newer update is available (a server with an older version also answers with the own version of the client).
- `--query-timeout=SECONDS` changes how long to wait for the server (default 5). The other settings (`--server_ip`, `--server_port`, ...) work as usual.

The signing keys are created once by the update server (`public_key_path` and `private_key_path` in `update_server.cfg`) and reused for all updates. **The client pins the public key:** the first update is verified with the key from the server and the key is stored in the client's `public_key_path`, all later updates must be signed with the same key. For devices in the field it is safer to copy the server's public key file to the device before the first start. If you replace the signing key on purpose (`regenerate_keys = true`), delete the pinned key file on all clients.

The settings are explained in [UpdateServer/update_server.cfg.example](UpdateServer/update_server.cfg.example) and [UpdateClient/update_client.cfg.example](UpdateClient/update_client.cfg.example). The update server reads `update_server.cfg` and the update client `update_client.cfg` from their project folder (`UpdateServer` / `UpdateClient`).

# Tests

The tests are in the project `CamTests`, a console program, which runs all tests and returns a value other than 0 if one fails. They cover the shared code (`Cam-Core`: settings, files, signatures and keys, sockets, zip files, the process handling), the message layout of the protocol, and the parts of the server, which record videos (schedule and AVI files). They need neither a camera nor OpenCV.

- **Windows:** run `Setup.py`, open `CamVision.sln`, build the project `CamTests` and run it (or run `bin/Debug/CamTests.exe`). From a console: `msbuild CamVision.sln "/t:Tests\CamTests" /p:Configuration=Debug /p:Platform=x64`.
- **Linux:** `python3 Setup.py`, then `make CamTests config=debug -j4` and run `bin/Debug/CamTests`.
- `CamTests Config` runs only the tests, whose name contains "Config" (several words can be given), `CamTests --list` lists all tests.

New tests are added with `TEST(Suite, Name) { ... }` in a file in `CamTests/src` (it is picked up on the next premake run), with `CHECK(...)` and `CHECK_EQ(a, b)`, which report a failure and go on, and `REQUIRE(...)`, which also ends the test. A test, which needs files, uses `TempDir` (a folder, which is deleted again).

The tests run on every push and pull request in GitHub Actions on Windows and Linux, in Debug and Release (`.github/workflows/tests.yml`).

# Screenshots

The CamClient application running on a Raspberry Pi 3B with the standard Raspberry Pi touch screen, by day and by night:

![day-time](/Images/client_screenshot_day.jpeg?raw=true "picture from the client at day-time")
![night-time](/Images/client_screenshot_night.jpeg?raw=true "picture from the client at night-time")
