# FFmpeg 进度行解析

`src/services/ffmpeg/FfmpegProgress.h` 提供无状态的
`FfmpegProgress::parseLine(QByteArray)`，由视频打包和还原共同调用。
它去除首尾空白，按第一个 `=` 分割键和值，返回 `std::optional<Field>`。
空行、缺少分隔符及空键返回空值，不调用负长度的 `QByteArray::first()`。

调用方仍负责 stdout 的行缓冲、所需键选择和数值转换。还原器仅在整数转换
成功、时间非负且已知总时长时，使用 `out_time_us` 更新进度。FFmpeg 6.1
在流复制时可能省略 `frame`。还原器通过 `-abort_on empty_output_stream`
检查已映射的流是否有数据，并核对退出状态和输出文件大小。

`AuditRegressionTest::malformedFfmpegProgressIsIgnored` 验证异常行及正常
`out_time_us` 字段；既有打包、还原测试验证完整处理流程。

协议依据：[FFmpeg 的 `-progress` 文档](https://ffmpeg.org/ffmpeg.html)。
