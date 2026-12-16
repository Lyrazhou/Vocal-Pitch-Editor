# libmp3lame (LAME 3.100)

用于 MP3 导出的编码器库，许可证：LGPL-2.0（见 `COPYING`）。

* `include/lame.h`：LAME 3.100 公开头文件（下载自 https://lame.sourceforge.io/download.php ，源码 lame-3.100）。
* `lib/mingw-x86_64/libmp3lame.a`：为 MinGW-w64 交叉编译得到的静态库
  （配置：`./configure --host=x86_64-w64-mingw32 --disable-shared --enable-static --disable-frontend --disable-decoder --disable-mpglib`）。

MSVC / Linux 构建：安装 libmp3lame-dev（或 vcpkg `libmp3lame`）后 CMake 会自动找到；
未找到时自动关闭 MP3 导出（仅保留 WAV/FLAC），不影响其它功能。

LGPL 注意事项：静态链接分发二进制时，需要按 LGPL 要求提供可替换该库的方式或完整目标文件；详见 https://www.gnu.org/licenses/lgpl-2.1.html 。
LAME 官方下载与源码：https://lame.sourceforge.io/
