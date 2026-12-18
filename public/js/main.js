const APP_NAME = 'LED Matrix for Raspberry PI';
const APP_SHORT_NAME = 'PiTrix';
const VERSION = 'v26.12.18';

// Common Utils Functions
if (typeof (String.prototype.trim) === "undefined") {
    String.prototype.trim = function () {
        return String(this).replace(/^\s+|\s+$/g, '');
    };
}
if (typeof (String.prototype.toHHMMSS) === "undefined")
    String.prototype.toHHMMSS = function () {
        var sec_num = parseInt(this, 10);
        var hours = Math.floor(sec_num / 3600);
        var minutes = Math.floor((sec_num - (hours * 3600)) / 60);
        var seconds = sec_num - (hours * 3600) - (minutes * 60);
        if (hours < 10) { hours = "0" + hours; }
        if (minutes < 10) { minutes = "0" + minutes; }
        if (seconds < 10) { seconds = "0" + seconds; }
        var time = hours + ':' + minutes + ':' + seconds;
        return time;
    };

if (typeof (String.prototype.formatTimeToSeconds) === "undefined")
    String.prototype.formatTimeToSeconds = function (data) {
        // 怕格式不统一 统一下格式 都转为yyyy-MM-dd hh:mm:ss的格式
        //new Data().getTime中的getTime方法获取的是毫秒值除1000转为秒数
        // getTimeData1自己写的方法 秒数时间戳转yyyy-MM-dd hh:mm:ss的格式
        data = getTimeData1(new Data(data).getTime() / 1000);
        var time = data.split(" ")[1];
        var times = time.split(":");
        var second = 0;
        second += parseInt(times[0]) * 3600;
        second += parseInt(times[1]) * 60;
        second += parseInt(times[2]);
        return second
    };
// 生成等差数组
const range = n => Array.from(Array(n).keys());
function isEmpty(obj) {
    for(var prop in obj) {
        if(obj.hasOwnProperty(prop))
            return false;
    }

    return true;
}

const toFloat = s => {
    let value = parseFloat(s);
    if (undefined === s) value = 0;
    return isNaN(value) ? 0 : value;
};

const sum = arr => {
    let v = 0;
    arr.forEach(element => v += toFloat(element));
    return v;
};

/**
 * Get the average value of the array. Note that the negative values
 * and values greater than max (if given) will be excluded automatically
 * when calculating the average
 * @param {*} arr
 */
 const average = (arr, max = -1) => {
    let validArr = arr.filter(ele => !isNaN(ele));
    if (validArr.length === 0) return 'NA';
    validArr = validArr.map(x => +x)
    validArr = validArr.filter((ele) => {
        if (max > 0) {
            return (ele >= 0 && ele <= max)
        } else {
            return (ele >= 0)
        }
    });
    return sum(validArr) / validArr.length
 };


const arrayMin = function (arr) {
    arr = arr.map(x => +x)
    var min = arr[0];
    var len = arr.length;
    for (var i = 1; i < len; i++) {
        if (arr[i] < min) {
            min = arr[i];
        }
    }
    return min;
}

const arrayMax = function (arr) {
    arr = arr.map(x => +x)
    var max = arr[0];
    var len = arr.length;
    for (var i = 1; i < len; i++) {
        if (arr[i] > max) {
            max = arr[i];
        }
    }
    return max;
}


const max = arr => {
    let validArr = arr.filter(ele => !isNaN(ele));
    return validArr.length > 0 ? arrayMax(validArr) : 'NA';
}; //Not use Number.isNaN
const min = arr => {
    let validArr = arr.filter(ele => !isNaN(ele));
    return validArr.length > 0 ? arrayMin(validArr) : 'NA';
}; //Not use Number.isNaN
const fixed = (v, num) => isNaN(v) ? v : toFloat(v).toFixed(num); //Not use Number.isNaN
const toKB = bytes => fixed(toFloat(bytes) / 1024, 3);
const toMB = bytes => fixed(toKB(bytes) / 1024, 3);
const toGB = bytes => fixed(toMB(bytes) / 1024, 3);
const toTB = bytes => fixed(toGB(bytes) / 1024, 3);

const readableDigit = (v) => {
    return isNaN(v) ? v : toFloat(fixed(v, 2));
}
/**
 * Converts a long string of bytes into a readable format e.g KB, MB, GB, TB, YB
 *
 * @param {Int} num The number of bytes.
 */
const readableBytes = (bytes) => {
    let i = bytes > 0 ? Math.floor(Math.log(bytes) / Math.log(1024)) : 0;
    let sizes = ['B', 'KB', 'MB', 'GB', 'TB', 'PB', 'EB', 'ZB', 'YB'];
    return (bytes / Math.pow(1024, i)).toFixed(2) * 1 + ' ' + sizes[i];
};
const readableKB = kb => readableBytes(kb * 1024);
const readableMB = mb => readableKB(mb * 1024);
const readableGB = gb => readableMB(gb * 1024);
const readableTB = tb => readableGB(tb * 1024);
const strToGBValue = value => {
    let gbValue = parseFloat(value.replace(/[^\d.]/g, ''));
    if (value.includes('GB')) {
        return gbValue;
    }else if (value.includes('TB')) {
        gbValue = gbValue * 1024;
    } else if (value.includes('MB')) {
        gbValue = gbValue / 1024;
    } else if (value.includes('KB')) {
        gbValue = gbValue / 1024 / 1024;
    } else if (value.includes(' B')) {
        gbValue = gbValue / 1024 / 1024 / 1024;
    } else if (value.includes('PB')) {
        gbValue = gbValue * 1024 * 1024;
    } else if (value.includes('EB')) {
        gbValue = gbValue * 1024 * 1024 * 1024;
    } else if (value.includes('ZB')) {
        gbValue = gbValue * 1024 * 1024 * 1024 * 1024;
    } else if (value.includes('YB')) {
        gbValue = gbValue * 1024 * 1024 * 1024 * 1024 * 1024;
    }

    return gbValue;
}

// import {onMounted, ref,defineProps,watch,toRefs} from 'vue'
const onMounted = Vue.onMounted;
const onBeforeUnmount = Vue.onBeforeUnmount;
const ref = Vue.ref;
const defineProps = Vue.defineProps;
const watch = Vue.watch;
const toRefs = Vue.toRefs;
const reactive = Vue.reactive;
const inject = Vue.inject;  // 子级组件使用inject来获取上级组件传递过来的数据
const provide = Vue.provide; //在父组件使用provide可向子代组件传递数据
const ElNotification = ElementPlus.ElNotification;


// Component
const EChart = {
    name: 'EChart',
    template: '<div class="echart" :id="`chartDom-${id}`" style="width: 100%; height: 600px"></div>',
    props: {
        option: Object,
        id: {
            type: [Number, String]
        },
    },
    setup(props) {
        const echarts = inject("echarts");
        //获取 dom 和 父组件数据 并定义"myChart"用于初始化图表
        let myChart = null;
        //重绘图表函数
        const resizeHandler = () => {
            myChart.resize();
        };
        //设置防抖，保证无论拖动窗口大小，只执行一次获取浏览器宽高的方法
        const debounce = (fun, delay) => {
            let timer;
            return function () {
                if (timer) {
                    clearTimeout(timer);
                }
                timer = setTimeout(() => {
                    fun();
                }, delay);
            }
        };
        const cancelDebounce = debounce(resizeHandler, 1000);
        //页面成功渲染，开始绘制图表
        onMounted(() => {
            //配置为 svg 形式，预防页面缩放而出现模糊问题；图表过于复杂时建议使用 Canvas
            myChart = echarts.init(document.getElementById(`chartDom-${props.id}`), null, { renderer: 'canvas' })
            if (props.option) myChart.setOption(props.option, true);
            //自适应不同屏幕时改变图表尺寸
            window.addEventListener('resize', cancelDebounce);
        });
        //页面销毁前，销毁事件和实例
        onBeforeUnmount(() => {
            window.removeEventListener('resize', cancelDebounce)
            myChart.dispose()
        });
        //监听图表数据时候变化，重新渲染图表
        watch(() => props.option, () => {
            myChart.setOption(props.option, true);
        }, { deep: true });
    },
    methods: {
    }
}

const option = reactive({
});


function getRndInteger(min, max) {
    return Math.floor(Math.random() * (max - min)) + min;
}
function shuffle(array) {
    let currentIndex = array.length, randomIndex;
    // While there remain elements to shuffle...
    while (currentIndex != 0) {
        // Pick a remaining element...
        randomIndex = Math.floor(Math.random() * currentIndex);
        currentIndex--;
        // And swap it with the current element.
        [array[currentIndex], array[randomIndex]] = [array[randomIndex], array[currentIndex]];
    }
    return array;
}

function decimalToCssRgb(decimalColor) {
  // 分别提取红色、绿色和蓝色的值
  var red = (decimalColor >> 16) & 255;
  var green = (decimalColor >> 8) & 255;
  var blue = decimalColor & 255;

  // 将 RGB 值转换为 #RGB 格式
  return '#' + red.toString(16).padStart(2, '0') +
                 green.toString(16).padStart(2, '0') +
                 blue.toString(16).padStart(2, '0');
}

function loc_to_led_id(row, col)
{
	return col % 2 == 0 ? (col * 8) + row : (col * 8) + (8 - row - 1);
}

const App = {
  // Register all SVG icons for ElementPlus
  components: (() => {
    const components = {};
    for (const [key, component] of Object.entries(ElementPlusIconsVue)) {
      if (key === "Menu") {
        components["ELMenu"] = component;
      } else {
        components[key] = component;
      }
    }
    components["EChart"] = EChart;
    // console.log(ElementPlus);
    return components;
  })(),
  setup() {
    provide("echarts", echarts);
  },
  data() {
    return {
      configData: {
        app_repeat_time: 0,
        enable_bme_app: 0,
        enable_pi_temp_app: 1,
        brightness: 0,
        night_end_hour: 0,
        night_start_hour: 0,
        start_hour: 0,
        stop_hour: 0,
        transition_delay_ms: 0,
        weather_url: "",
        pi_temp_path: "",
        weather_user_agent:"",
      },
      intervalId: -1,
      eventSource: null, // SSE 连接
      sseConnected: false, // SSE 连接状态
      cellSize: 20,
      matrixWidth: 32,
      matrixHeight: 8,
      matrixData: [
        [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,],
        [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,],
        [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,],
        [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,],
        [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,],
        [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,],
        [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,],
        [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,],
        [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,],
      ],
      screenFreq: 1000,
      ledString: [],
      screenData: `{
          "text": {
              "textString": "Test",
              "bigFont": "false",
              "scrollText": "auto",
              "scrollTextDelay": 20,
              "centerText": "true",
              "position": {
                  "x": 8,
                  "y": 1
              },
              "color": {
                  "r": 255,
                  "g": 0,
                  "b": 0
              },
              "hexColor": "FF0000"
          },
          "bitmap": {
              "data": [0,0,0,53247,0,0,0,0,0,53247,0,53247,0,53247,0,0,0,0,53247,53247,53247,0,0,0,53247,53247,53247,0,53247,53247,53247,0,0,0,53247,53247,53247,0,0,0,0,53247,0,53247,0,53247,0,0,0,0,0,53247,0,0,0,0,0,0,0,0,0,0,0,0],
              "position": {
                  "x": 0,
                  "y": 0
              },
              "size": {
                  "width": 8,
                  "height": 8
              }
          },
          "switchAnimation": {
              "aktiv": "true",
              "animation": "fade",
              "data": [0, 0, 0, 0, 0, 0],
              "width": 8
          }
      }`,
      result: "",
      slideHeight: "200px",
      logContents: "",
      logContentsRawList: [],
      commandData: {},
      currentTagName: "",
      logFileList: [],
      option: option,
      version: VERSION,
      appName: APP_NAME,
      appShortName: APP_SHORT_NAME,
    };
  },
  mounted() {
    // window.addEventListener('resize', this.resizeCharts);
    document.title = `${this.appShortName}_${this.version}`;
    this.drawMatrix();
    this.connectSSE(); // 连接 SSE
  },
  beforeDestroy() {
    // window.addEventListener('resize',this.resizeCharts);
    this.disconnectSSE(); // 断开 SSE 连接
  },
  created() { 
    this.loadConfig();
  },
  methods: {
    // 连接 SSE
    connectSSE() {
      if (this.eventSource) {
        this.eventSource.close();
      }

      console.log('Connecting to SSE /api/screen_sse...');
      this.eventSource = new EventSource('/api/screen_sse');

      // 监听 screen_update 事件
      this.eventSource.addEventListener('screen_update', (event) => {
        try {
          const data = JSON.parse(event.data);
          this.ledString = data.ledstring;
          this.drawMatrix(); // 收到数据后立即重绘
          
          if (!this.sseConnected) {
            this.sseConnected = true;
            console.log('SSE connected successfully');
            ElNotification({
              title: "SSE Connected",
              message: "Real-time screen update enabled",
              type: "success",
              duration: 2000,
            });
          }
        } catch (error) {
          console.error('Error parsing SSE data:', error);
        }
      });

      // 监听连接打开
      this.eventSource.onopen = () => {
        console.log('SSE connection opened');
      };

      // 监听错误
      this.eventSource.onerror = (error) => {
        console.error('SSE connection error:', error);
        this.sseConnected = false;
        
        ElNotification({
          title: "SSE Error",
          message: "Connection lost, retrying...",
          type: "warning",
          duration: 3000,
        });

        // 自动重连（浏览器会自动重连，但我们也可以手动控制）
        if (this.eventSource.readyState === EventSource.CLOSED) {
          console.log('SSE connection closed, reconnecting in 3s...');
          setTimeout(() => {
            this.connectSSE();
          }, 3000);
        }
      };
    },

    // 断开 SSE
    disconnectSSE() {
      if (this.eventSource) {
        console.log('Disconnecting SSE...');
        this.eventSource.close();
        this.eventSource = null;
        this.sseConnected = false;
      }
    },

    // 手动暂停屏幕更新（关闭 SSE）
    suspendScreen() {
      this.disconnectSSE();
      ElNotification({
        title: "Screen Update Paused",
        message: "SSE connection closed",
        type: "info",
      });
    },

    // 手动恢复屏幕更新（重新连接 SSE）
    continueScreen() {
      this.connectSSE();
    },

    // 刷新屏幕（手动获取一次数据 - 降级方案）
    async refreshScreen() {
      try {
        const response = await axios.get("/api/screen");
        this.ledString = response.data.ledstring;
        this.drawMatrix();
      } catch (error) {
        console.error('Error refreshing screen:', error);
      }
    },

    drawMatrix() {
      const canvas = this.$refs.matrixCanvas;
      if (!canvas) return;
      
      const ctx = canvas.getContext('2d');
      ctx.clearRect(0, 0, canvas.width, canvas.height);
      
      for (let y = 0; y < this.matrixHeight; y++) {
        for (let x = 0; x < this.matrixWidth; x++) {
          const ledIndex = loc_to_led_id(y, x);
          const color = this.ledString[ledIndex] || 0;
          ctx.fillStyle = decimalToCssRgb(color); // 点亮的颜色
          ctx.fillRect(x * this.cellSize, y * this.cellSize, this.cellSize, this.cellSize);
          // 绘制矩形边框
          ctx.strokeStyle = 'silver'; // 边框颜色
          ctx.lineWidth = 1; // 边框宽度
          ctx.strokeRect(x * this.cellSize, y * this.cellSize, this.cellSize, this.cellSize);
        }
      }
    },
    async loadConfig() {
      try {
        const response = await axios.get("/api/config");
        ElNotification({
          title: "Success",
          message: `Current configuration loaded.`,
          type: "success",
        });
        this.configData = response.data;
      } catch (error) {
        console.error("Error load config - ", error);
        ElNotification({
          title: "Error",
          message: `Error load config - ${error}`,
          type: "error",
        });
      }
    },
    async saveConfig() {
      try {
        const response = await axios.post("/api/config", {"config": this.configData});
        ElNotification({
          title: "Success",
          message: `${response.data.result}`,
          type: "success",
        });
      } catch (error) {
        console.error("Error submitting form:", error);
        ElNotification({
          title: "Error",
          message: `Error submitting form - ${error}`,
          type: "error",
        });
      }
    },
    async updateScreen() {
      try {
        const response = await axios.post("/api/screen", JSON.parse(this.screenData));
        ElNotification({
          title: "Success",
          message: `${response.data.result}`,
          type: "success",
        });
      } catch (error) {
        console.error("Error submitting form:", error);
        ElNotification({
          title: "Error",
          message: `Error submitting form - ${error}`,
          type: "error",
        });
      }
    },

    headerStyle() {
      return {
        textAlign: "left",
        fontSize: "10px",
        padding: "0 0 0 0",
      };
    },
    finalCellStyle(row) {
      return {
        textAlign: "left",
        fontSize: "12px",
      };
    },
    sortTableColumn(key) {
      let regDigit = /^([1-9][\d]*|0)(\.[\d]+).*$/;
      return (a, b) => {
        let va = a[key];
        let vb = b[key];
        let ret = va > vb ? 1 : -1;
        if (regDigit.test(a[key]) && regDigit.test(b[key])) {
          va = typeof va === "string" ? va.replace(/[^\d.]/g, "") : va;
          vb = typeof vb === "string" ? vb.replace(/[^\d.]/g, "") : vb;
          if (va && vb) {
            try {
              va = parseFloat(va);
              vb = parseFloat(vb);
              return va > vb ? 1 : -1;
            } catch (error) {
              return ret;
            }
          } else {
            return ret;
          }
        } else {
          return ret;
        }
      };
    },
    getRndRange(min = 0, max) {
      return Math.floor(Math.random() * (max - min)) + min;
    },
  },
};





const app = Vue.createApp(App);
app.use(ElementPlus);
app.mount("#app");