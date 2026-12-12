# 文明样区离线图集

[图集脚本](../tools/study_index.py) 汇总 [14 个固定样区](../engine/settlement/scenarios.hpp) 的实机截图与诊断图。使用 Python 3 标准库，生成的网页直接从本地文件读取图像，无需服务器或外网。

每个样区在图集目录中使用自己的键名作为子目录。用 `omg_civilization study KEY DIRECTORY` 生成 [统计表和八幅 SVG](../tools/study.cpp)。用同一构建的 `omg_runtime --headless --settlement study-KEY --validation --frames 4 --capture ...` 保存画面，将标准输出与错误输出存为该子目录的 `runtime.log`，把 PPM 无损转为 `frame.png`。例如只查看一个样区时可运行以下命令。

```sh
root=build/geo/preview
folder="$root/xiangzhou"
build/release/omg_civilization study xiangzhou "$folder"
build/release/omg_runtime --headless --settlement study-xiangzhou --validation --frames 4 \
    --capture "$folder/frame.ppm" > "$folder/runtime.log" 2>&1
ffmpeg -v error -y -i "$folder/frame.ppm" "$folder/frame.png"
python3 tools/study_index.py "$root" --partial
```

完整图集使用 `python3 tools/study_index.py build/geo/atlas`。脚本默认要求所有样区到齐，`--partial` 只跳过尚未创建的样区目录。脚本核对 SVG、统计表和运行日志中的样区及规划标识，检查建筑、田块和工业设施记录数与汇总一致。PNG 仅检查文件签名，仍需保证使用同次运行的截图，并实际检查画面。脚本不会替代 Vulkan 验证或独立测试。

打开目录里的 `index.html` 可用箭头或列表切换样区，选择地图后切换样区会保留同一图层。点击图片放大，再点恢复。地址片段如 `#xiangzhou/land` 可定位样区及图层。根目录已有 `inspector.html` 或 `timings.csv` 时，生成器会加入相应链接。默认世界检查器的规划参数与单独覆盖画像、人口预算的样区可能不同，应核对规划 ID。复制时保留整个图集目录。

全球样区地图反映统计规划，全球建筑密度采用住宅户数代理。其他样区的画像和聚落图展示周边区域，余下六图展示局部测区。右栏建筑、工业、农业、绿地和居民估计均取局部统计。桥隧专用样区的聚落街网计数可以为零，线路结构见道路等级图。

## 批量复验

在有 Vulkan 窗口的会话中，运行以下命令可生成完整输出。脚本会替换指定输出目录里的同名报告，请把自有数据放到其他位置。

```sh
cmake --preset release
cmake --build --preset release
python3 tools/capture_studies.py build/release build/geo/atlas
```

首轮逐区执行 CLI，启动四帧验证层会话并比对两个 ID，FFmpeg 只对读回的 PPM 做无损转码。第二轮重新启动未开验证层的 64 帧性能会话，跳过前八帧，输出每区原始帧表和合并的 timings.csv。可用 `--only capture` 或 `--only profile` 单独复验其中一轮。后者依赖已完成的首轮输出。
