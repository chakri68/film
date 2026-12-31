import { createRoot } from "react-dom/client";
import { App } from "./App";
import { call } from "./engine";
import "./style.css";

Object.assign(window, { darkroomCall: call }); // used by the browser tests
createRoot(document.getElementById("root")!).render(<App />);
