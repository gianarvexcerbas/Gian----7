import { initializeApp } from
  "https://www.gstatic.com/firebasejs/10.12.2/firebase-app.js";

import {
  getDatabase,
  ref,
  onValue,
  set
} from
  "https://www.gstatic.com/firebasejs/10.12.2/firebase-database.js";

import {
  getAuth,
  signInAnonymously
} from
  "https://www.gstatic.com/firebasejs/10.12.2/firebase-auth.js";

// =====================================================
// GIAN FIREBASE CONFIGURATION
// =====================================================

const firebaseConfig = {
  apiKey: "AIzaSyA2asUvUStpwcfK0Sk710jhHSHvUcS1Cs4",
  authDomain: "gian-8f559.firebaseapp.com",
  databaseURL:
    "https://gian-8f559-default-rtdb.europe-west1.firebasedatabase.app",
  projectId: "gian-8f559",
  storageBucket: "gian-8f559.firebasestorage.app",
  messagingSenderId: "116902822790",
  appId: "1:116902822790:web:0f959cac7580d8bdc6a207",
  measurementId: "G-MHXTS1H3DH"
};

// =====================================================
// FIREBASE INITIALIZATION
// =====================================================

const firebaseApp = initializeApp(firebaseConfig);
const database = getDatabase(firebaseApp);
const auth = getAuth(firebaseApp);

// Firebase references
const dataRef = ref(database, "ESP32_Data");
const ledControlRef = ref(database, "LED_Control");
const ledStatusRef = ref(database, "LED_Status");
const motionRef = ref(database, "Motion_Status/detected");

// =====================================================
// GLOBAL VARIABLES
// =====================================================

let allSensorData = {};
let selectedDate = "";
let sensorChart = null;

let manualLEDStates = {
  LED1: false,
  LED2: false
};

let actualLEDStates = {
  LED1: false,
  LED2: false
};

let motionDetected = false;

let authReady = false;
let controlDataReady = false;

// =====================================================
// DOM ELEMENTS
// =====================================================

const currentTemperature =
  document.getElementById("currentTemperature");

const currentHumidity =
  document.getElementById("currentHumidity");

const historyDate =
  document.getElementById("historyDate");

const historyBody =
  document.getElementById("historyTableBody");

const recordCount =
  document.getElementById("recordCount");

const totalRecordCount =
  document.getElementById("totalRecordCount");

const toggleHistory =
  document.getElementById("toggleHistory");

const historyContent =
  document.getElementById("historyContent");

const statusText =
  document.getElementById("statusText");

const statusDot =
  document.getElementById("statusDot");

const motionIndicator =
  document.getElementById("motionIndicator");

const motionDescription =
  document.getElementById("motionDescription");

// =====================================================
// FIREBASE CONNECTION STATUS
// =====================================================

function setFirebaseStatus(text, connected) {
  statusText.textContent = text;

  if (connected) {
    statusDot.classList.add("connected");
  } else {
    statusDot.classList.remove("connected");
  }
}

// =====================================================
// NUMBER HELPERS
// =====================================================

function toNumber(value) {
  const number = Number(value);

  return Number.isFinite(number) ? number : null;
}

function formatNumber(value) {
  if (value === null || value === undefined) {
    return "--";
  }

  return Number(value).toFixed(1);
}

// =====================================================
// GET AVAILABLE DATES
// =====================================================

function getDateList(data) {
  return Object.keys(data || {})
    .filter(key =>
      data[key] &&
      typeof data[key] === "object" &&
      !Array.isArray(data[key])
    )
    .sort()
    .reverse();
}

// =====================================================
// GET READINGS FOR SELECTED DATE
// =====================================================

function getReadingsForDate(date) {
  const result = [];

  if (!date) return result;

  const dayData = allSensorData[date];

  if (!dayData || typeof dayData !== "object") {
    return result;
  }

  Object.keys(dayData).sort().forEach(time => {
    const reading = dayData[time];

    if (!reading || typeof reading !== "object") {
      return;
    }

    const temperature = toNumber(reading.temperature);
    const humidity = toNumber(reading.humidity);

    if (temperature === null && humidity === null) {
      return;
    }

    result.push({
      time,
      temperature,
      humidity
    });
  });

  return result;
}

// =====================================================
// GET LATEST SENSOR READING
// =====================================================

function getLatestReading(data) {
  let latest = null;

  const dates = Object.keys(data || {}).sort();

  for (const date of dates) {
    const dayData = data[date];

    if (!dayData || typeof dayData !== "object") {
      continue;
    }

    const times = Object.keys(dayData).sort();

    for (const time of times) {
      const reading = dayData[time];

      if (!reading || typeof reading !== "object") {
        continue;
      }

      const temperature = toNumber(reading.temperature);
      const humidity = toNumber(reading.humidity);

      if (temperature === null && humidity === null) {
        continue;
      }

      latest = {
        date,
        time,
        temperature,
        humidity
      };
    }
  }

  return latest;
}

// =====================================================
// COUNT ALL FIREBASE RECORDS
// =====================================================

function countAllRecords(data) {
  let total = 0;

  Object.keys(data || {}).forEach(date => {
    const dayData = data[date];

    if (!dayData || typeof dayData !== "object") {
      return;
    }

    Object.keys(dayData).forEach(time => {
      const reading = dayData[time];

      if (!reading || typeof reading !== "object") {
        return;
      }

      const temperature = toNumber(reading.temperature);
      const humidity = toNumber(reading.humidity);

      if (temperature !== null || humidity !== null) {
        total++;
      }
    });
  });

  return total;
}

// =====================================================
// POPULATE DATE SELECTOR
// =====================================================

function populateDateSelect() {
  const dates = getDateList(allSensorData);

  historyDate.innerHTML = "";

  if (dates.length === 0) {
    const option = document.createElement("option");
    option.value = "";
    option.textContent = "NO DATES AVAILABLE";
    historyDate.appendChild(option);
    return;
  }

  dates.forEach(date => {
    const option = document.createElement("option");
    option.value = date;
    option.textContent = date;
    historyDate.appendChild(option);
  });

  if (!dates.includes(selectedDate)) {
    selectedDate = dates[0];
  }

  historyDate.value = selectedDate;
}

// =====================================================
// UPDATE CURRENT SENSOR VALUES
// =====================================================

function updateCurrentReading() {
  const latest = getLatestReading(allSensorData);

  if (!latest) {
    currentTemperature.textContent = "-- °C";
    currentHumidity.textContent = "-- %";
    return;
  }

  currentTemperature.textContent =
    formatNumber(latest.temperature) + " °C";

  currentHumidity.textContent =
    formatNumber(latest.humidity) + " %";
}

// =====================================================
// UPDATE SENSOR GRAPH
// =====================================================

function updateChart() {
  if (typeof Chart === "undefined") {
    console.error("Chart.js is not loaded.");
    return;
  }

  const date = historyDate.value;
  const readings = getReadingsForDate(date);

  const labels = readings.map(item => item.time);
  const temperatures = readings.map(item => item.temperature);
  const humidities = readings.map(item => item.humidity);

  const canvas = document.getElementById("sensorChart");

  if (!canvas) return;

  if (sensorChart) {
    sensorChart.destroy();
    sensorChart = null;
  }

  sensorChart = new Chart(canvas, {
    type: "line",

    data: {
      labels,

      datasets: [
        {
          label: "Temperature (°C)",
          data: temperatures,
          yAxisID: "temperature",
          tension: 0.3,
          borderWidth: 2,
          pointRadius: 3,
          borderColor: "#4c9fff",
          backgroundColor: "rgba(76,159,255,0.10)",
          spanGaps: true
        },

        {
          label: "Humidity (%)",
          data: humidities,
          yAxisID: "humidity",
          tension: 0.3,
          borderWidth: 2,
          pointRadius: 3,
          borderColor: "#8abfff",
          backgroundColor: "rgba(138,191,255,0.08)",
          spanGaps: true
        }
      ]
    },

    options: {
      responsive: true,
      maintainAspectRatio: false,

      interaction: {
        mode: "index",
        intersect: false
      },

      plugins: {
        legend: {
          labels: {
            color: "#b7c1c9"
          }
        }
      },

      scales: {
        x: {
          ticks: {
            color: "#697681"
          },
          grid: {
            color: "#252d34"
          }
        },

        temperature: {
          type: "linear",
          position: "left",

          title: {
            display: true,
            text: "Temperature (°C)",
            color: "#697681"
          },

          ticks: {
            color: "#697681"
          },

          grid: {
            color: "#252d34"
          }
        },

        humidity: {
          type: "linear",
          position: "right",

          title: {
            display: true,
            text: "Humidity (%)",
            color: "#697681"
          },

          ticks: {
            color: "#697681"
          },

          grid: {
            drawOnChartArea: false
          }
        }
      }
    }
  });
}

// =====================================================
// UPDATE SENSOR HISTORY TABLE
// =====================================================

function updateHistory() {
  const date = historyDate.value;
  const readings = getReadingsForDate(date);

  historyBody.innerHTML = "";
  recordCount.textContent = readings.length;

  if (readings.length === 0) {
    const row = document.createElement("tr");
    row.classList.add("empty-row");

    const cell = document.createElement("td");
    cell.colSpan = 3;
    cell.textContent = "NO SENSOR DATA";

    row.appendChild(cell);
    historyBody.appendChild(row);
    return;
  }

  readings.slice().reverse().forEach((reading, index) => {
    const row = document.createElement("tr");

    if (index === 0) {
      row.classList.add("latest");
    }

    const timeCell = document.createElement("td");
    const temperatureCell = document.createElement("td");
    const humidityCell = document.createElement("td");

    timeCell.textContent = reading.time;

    temperatureCell.textContent =
      formatNumber(reading.temperature) + " °C";

    humidityCell.textContent =
      formatNumber(reading.humidity) + " %";

    row.appendChild(timeCell);
    row.appendChild(temperatureCell);
    row.appendChild(humidityCell);

    historyBody.appendChild(row);
  });
}

// =====================================================
// UPDATE COMPLETE DASHBOARD
// =====================================================

function updateDashboard() {
  const dates = getDateList(allSensorData);

  updateCurrentReading();

  totalRecordCount.textContent =
    countAllRecords(allSensorData);

  if (dates.length === 0) {
    selectedDate = "";
    populateDateSelect();
    updateChart();
    updateHistory();
    return;
  }

  if (!dates.includes(selectedDate)) {
    selectedDate = dates[0];
  }

  populateDateSelect();
  updateChart();
  updateHistory();
}

// =====================================================
// UPDATE LED DISPLAY
// =====================================================

function updateLEDDisplay(ledNumber) {
  const key = ledNumber === 1 ? "LED1" : "LED2";

  const status = document.getElementById(
    `relay${ledNumber}Status`
  );

  const button = document.getElementById(
    `relay${ledNumber}Button`
  );

  if (!status || !button) return;

  const actualOn = actualLEDStates[key];
  const manualOn = manualLEDStates[key];

  status.textContent = actualOn ? "ON" : "OFF";

  status.classList.toggle("on", actualOn);

  // Button shows the next manual command.
  button.textContent = manualOn ? "TURN OFF" : "TURN ON";

  button.disabled = !(authReady && controlDataReady);
}

function updateAllLEDDisplays() {
  updateLEDDisplay(1);
  updateLEDDisplay(2);
}

// =====================================================
// MOTION STATUS DISPLAY
// =====================================================

function updateMotionDisplay() {
  if (motionDetected) {
    motionIndicator.textContent = "MOTION DETECTED";
    motionIndicator.classList.add("detected");

    motionDescription.textContent =
      "PIR detected movement. Both LEDs are automatically ON.";
  } else {
    motionIndicator.textContent = "NO MOTION";
    motionIndicator.classList.remove("detected");

    motionDescription.textContent =
      "No movement detected. LEDs follow their manual settings.";
  }
}

// =====================================================
// CONTROL LED THROUGH FIREBASE
// =====================================================

async function controlLED(ledNumber, turnOn) {
  if (!authReady) {
    alert("Firebase authentication is not ready.");
    return;
  }

  if (!controlDataReady) {
    alert("Waiting for Firebase LED control data.");
    return;
  }

  const key = ledNumber === 1 ? "LED1" : "LED2";

  const button = document.getElementById(
    `relay${ledNumber}Button`
  );

  button.disabled = true;

  try {
    await set(
      ref(database, `LED_Control/${key}`),
      Boolean(turnOn)
    );

    console.log(
      `[FIREBASE LED] ${key}: ${turnOn ? "ON" : "OFF"}`
    );

  } catch (error) {
    console.error("[LED CONTROL ERROR]", error);

    alert(
      "Unable to control LED. Check Firebase Authentication and Database Rules."
    );

  } finally {
    updateAllLEDDisplays();
  }
}

// =====================================================
// LED BUTTON EVENTS
// =====================================================

document.getElementById("relay1Button")
  .addEventListener("click", () => {
    controlLED(1, !manualLEDStates.LED1);
  });

document.getElementById("relay2Button")
  .addEventListener("click", () => {
    controlLED(2, !manualLEDStates.LED2);
  });

document.getElementById("relay1Button").disabled = true;
document.getElementById("relay2Button").disabled = true;

// =====================================================
// DATE SELECTOR EVENT
// =====================================================

historyDate.addEventListener("change", function() {
  selectedDate = this.value;
  updateChart();
  updateHistory();
});

// =====================================================
// SHOW / HIDE HISTORY
// =====================================================

toggleHistory.addEventListener("click", function() {
  const isHidden =
    historyContent.classList.contains("hidden");

  if (isHidden) {
    historyContent.classList.remove("hidden");
    toggleHistory.textContent = "HIDE HISTORY";
    updateHistory();
  } else {
    historyContent.classList.add("hidden");
    toggleHistory.textContent = "SHOW HISTORY";
  }
});

// =====================================================
// FIREBASE SENSOR LISTENER
// =====================================================

console.log("=================================");
console.log("GIAN // ACTIVITY 7 MONITOR");
console.log("CONNECTING TO FIREBASE");
console.log("Sensor path: /ESP32_Data");
console.log("=================================");

setFirebaseStatus("CONNECTING", false);

onValue(
  dataRef,

  snapshot => {
    allSensorData = snapshot.val() || {};

    setFirebaseStatus("CONNECTED", true);

    updateDashboard();

    console.log(
      "[FIREBASE SENSOR]",
      countAllRecords(allSensorData),
      "records"
    );
  },

  error => {
    console.error("[FIREBASE SENSOR READ ERROR]", error);
    setFirebaseStatus("ERROR", false);
  }
);

// =====================================================
// FIREBASE AUTHENTICATION
// =====================================================

signInAnonymously(auth)
  .then(() => {
    authReady = true;

    console.log("[AUTH] Anonymous authentication successful.");

    updateAllLEDDisplays();
  })
  .catch(error => {
    authReady = false;

    console.error("[AUTH] Anonymous sign-in failed:", error);

    alert(
      "Firebase login failed. Enable Anonymous Authentication."
    );

    updateAllLEDDisplays();
  });

// =====================================================
// FIREBASE MANUAL LED COMMAND LISTENER
// =====================================================

onValue(
  ledControlRef,

  snapshot => {
    const data = snapshot.val() || {};

    manualLEDStates.LED1 = data.LED1 === true;
    manualLEDStates.LED2 = data.LED2 === true;

    controlDataReady = true;

    updateAllLEDDisplays();

    console.log("[MANUAL LED COMMANDS]", manualLEDStates);
  },

  error => {
    controlDataReady = false;

    console.error("[LED CONTROL READ ERROR]", error);

    updateAllLEDDisplays();
  }
);

// =====================================================
// FIREBASE ACTUAL LED STATUS LISTENER
// =====================================================

onValue(
  ledStatusRef,

  snapshot => {
    const data = snapshot.val() || {};

    actualLEDStates.LED1 = data.LED1 === true;
    actualLEDStates.LED2 = data.LED2 === true;

    updateAllLEDDisplays();

    console.log("[ACTUAL LED STATUS]", actualLEDStates);
  },

  error => {
    console.error("[LED STATUS READ ERROR]", error);
  }
);

// =====================================================
// FIREBASE PIR MOTION STATUS LISTENER
// =====================================================

onValue(
  motionRef,

  snapshot => {
    motionDetected = snapshot.val() === true;

    updateMotionDisplay();

    console.log(
      "[PIR MOTION]",
      motionDetected ? "DETECTED" : "NO MOTION"
    );
  },

  error => {
    console.error("[MOTION STATUS READ ERROR]", error);
  }
);

console.log("GIAN ACTIVITY 7 DASHBOARD READY");