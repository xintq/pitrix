# 前端第三方许可

旧版控制台 `public/index.html` 使用随仓库提供的前端组件。下表链接到上游发行来源和对应的许可原文。许可文件仅规范了换行和行尾空白。

| 组件及发行来源 | 许可与声明 |
| --- | --- |
| [Vue 3.2.37](https://registry.npmjs.org/vue/-/vue-3.2.37.tgz) | [MIT](vue/LICENSE) |
| [Element Plus 2.2.5](https://github.com/element-plus/element-plus/blob/2.2.5/LICENSE) | [MIT](element-plus/LICENSE) |
| [@element-plus/icons-vue 2.0.5](https://registry.npmjs.org/@element-plus/icons-vue/-/icons-vue-2.0.5.tgz) | [MIT](element-plus-icons-vue/LICENSE) |
| [Axios 0.27.2](https://registry.npmjs.org/axios/-/axios-0.27.2.tgz) | [MIT](axios/LICENSE) |
| [Day.js 1.11.3](https://registry.npmjs.org/dayjs/-/dayjs-1.11.3.tgz) | [MIT](dayjs/LICENSE) |
| [Apache ECharts 5.3.2](https://registry.npmjs.org/echarts/-/echarts-5.3.2.tgz) | [Apache-2.0](echarts/LICENSE)、[NOTICE](echarts/NOTICE)、[内嵌 d3.js 代码的 BSD-3-Clause](echarts/licenses/LICENSE-d3) |
| [ZRender 5.3.1](https://registry.npmjs.org/zrender/-/zrender-5.3.1.tgz) | [BSD-3-Clause](zrender/LICENSE) |
| [tslib 2.3.0](https://registry.npmjs.org/tslib/-/tslib-2.3.0.tgz) | [许可](tslib/LICENSE.txt)、[版权声明](tslib/CopyrightNotice.txt) |

`dayjs.min.js` 与 Day.js 1.11.3 发行包中的文件逐字节一致。其余主脚本已与相应发行包对照，比较时忽略换行和指向调试映射文件的注释。

ECharts 5.3.2 的依赖清单指定 ZRender 5.3.1。打包代码还包含 ZRender 5.3.0 的内部版本标识，这两个版本的许可原文完全相同。
