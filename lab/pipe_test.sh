#!/bin/sh
# 单组失败后继续运行其余测试。
status=0
/pipe_atomic || status=1
/pipe_interrupt || status=1
/pipe_resize || status=1
/pipe_combined || status=1
/pipe_analysis || status=1
exit "$status"
