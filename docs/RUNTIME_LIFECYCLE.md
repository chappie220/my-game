# 应用生命周期

`Application` 在创建窗口的线程调用借用的 `ApplicationHooks`。每个实例可运行一次。进入顺序为 initialize → startup → poll → update → render，最后调用 shutdown。poll 返回 quit 时直接结束，suspend 时每 16 ms 再次检查平台事件；恢复首帧丢弃隐藏期间的模拟时间。运行中调用 shutdown 请求在当前回调返回后退出。初始化、启动、更新或绘制抛出异常时，同一条关闭路径先释放部分构造的服务，再把异常传给入口。关闭钩子必须 noexcept。

Runtime 用按声明顺序构造的 Services 管理相互借用的对象。SDL 窗口先于 Vulkan 设备创建。计数内存资源和工作池先于资源管理器创建。Startup 异步准备参考网格，同时建立场景、相机及运动组件，等待资源就绪后才读取网格顶点。提交帧保留只读网格引用。退出时先解除窗口事件订阅，排空工作池，释放帧和场景；设备等待 GPU 并销毁 Vulkan 对象。随后释放 CPU 资源管理器、已汇合的工作池、内存资源，最后结束 SDL。构造途中抛出异常会按同样的依赖逆序析构已经构造的成员。

`FrameClock` 以秒为单位。elapsed 是相邻帧开始时的实际间隔，realTime 是累加的单调时间，variableDelta 是缩放后进入模拟预算的帧间隔。默认 60 Hz，每帧最多推进 8 步；丢弃的缩放时间记入 droppedTime，保留不到一步的余量。simulationTime 只累计已调度的固定步。暂停、窗口挂起和时间比例为零时，模拟时间保持原值。调用方可读取 alpha 实现插值，目前相机使用最近的模拟结果。帧率上限按单调时钟睡到本帧截止时间，超预算帧直接进入下一帧。

可在桌面通过 `omg_runtime --time-scale 0.5 --fps 60 --frames 120` 运行半速模拟。用 `--paused` 在保持窗口响应和呈现的同时暂停固定步更新。用 `--profile path.csv` 采样更新、提交和 GPU 时间。图形回归以 Vulkan 验证层、交换链回读、窗口缩放/恢复/关闭确认真实呈现。
