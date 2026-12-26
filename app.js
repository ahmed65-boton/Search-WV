// ==========================
		// Utilities / on-page log
		// ==========================
		var jsLogEl = document.getElementById("js-log");

		function uiLog(message, cls) {
			var line = document.createElement("div");
			line.className = cls || "";
			line.textContent = message;
			jsLogEl.appendChild(line);
			jsLogEl.scrollTop = jsLogEl.scrollHeight;
		}

		function clearUiLog() {
			jsLogEl.innerHTML = "";
		}

		function logPass(name, detail) {
			var msg = "[PASS] " + name + (detail ? " - " + detail : "");
			console.log(msg);
			uiLog(msg, "pass");
		}

		function logFail(name, detail) {
			var msg = "[FAIL] " + name + (detail ? " - " + detail : "");
			console.error(msg);
			uiLog(msg, "fail");
		}

		function logInfo(message) {
			console.log("[INFO] " + message);
			uiLog("[INFO] " + message, "info");
		}

		function assert(name, condition, detail) {
			if (condition) {
				logPass(name, detail);
				return true;
			}
			logFail(name, detail || "condition was false");
			return false;
		}

		// ==========================
		// HTML form read test
		// ==========================
		document.getElementById("html-form-read").addEventListener("click", function () {
			var textVal = document.getElementById("html-text-input").value;
			var selectVal = document.getElementById("html-select").value;
			var checked = document.getElementById("html-check").checked;
			var msg = "text='" + textVal + "', select='" + selectVal + "', checked=" + checked;
			document.getElementById("html-form-out").textContent = msg;
			console.log("[FORM] " + msg);
		});

		// ==========================
		// JS core tests
		// ==========================
		function testCoreJS() {
			logInfo("Running core JS tests...");
			var passCount = 0;
			var total = 0;

			function t(name, cond, detail) {
				total++;
				if (assert(name, cond, detail)) passCount++;
			}

			// Types & operators
			t("number addition", (1 + 2) === 3, "1+2===3");
			t("string concat", ("a" + "b") === "ab", "'a'+'b'==='ab'");
			t("boolean logic", (true && !false) === true, "true && !false");
			t("typeof number", typeof 42 === "number", typeof 42);
			t("typeof string", typeof "hi" === "string", typeof "hi");
			t("typeof function", typeof function () {} === "function", "function");

			// Arrays
			var arr = [1, 2, 3];
			arr.push(4);
			t("array push/length", arr.length === 4, "length=" + arr.length);
			var doubled = arr.map(function (n) { return n * 2; });
			t("array map", doubled[3] === 8, "doubled[3]=" + doubled[3]);
			var sum = arr.reduce(function (a, b) { return a + b; }, 0);
			t("array reduce", sum === 10, "sum=" + sum);

			// Objects
			var obj = { name: "engine", ok: true };
			obj.version = 1;
			t("object property access", obj.name === "engine" && obj.version === 1, "name=" + obj.name);

			// Functions / closures
			function makeAdder(x) {
				return function (y) { return x + y; };
			}
			var add5 = makeAdder(5);
			t("closure", add5(3) === 8, "add5(3)=" + add5(3));

			// Control flow
			var loopSum = 0;
			for (var i = 1; i <= 5; i++) {
				loopSum += i;
			}
			t("for loop", loopSum === 15, "sum 1..5=" + loopSum);

			// JSON
			var json = JSON.stringify({ a: 1, b: "x" });
			var parsed = JSON.parse(json);
			t("JSON parse/stringify", parsed.a === 1 && parsed.b === "x", json);

			// Math / random
			var r = Math.random();
			t("Math.random range", r >= 0 && r < 1, "r=" + r);
			t("Math.floor", Math.floor(3.9) === 3, "floor(3.9)=3");

			// Date
			var d = new Date();
			t("Date works", typeof d.getTime() === "number" && d.getTime() > 0, "time=" + d.getTime());

			// Error handling
			var caught = false;
			try {
				throw new Error("boom");
			} catch (e) {
				caught = e && e.message === "boom";
			}
			t("try/catch", caught, "caught Error('boom')");

			logInfo("Core JS tests done: " + passCount + "/" + total + " passed.");
			return { passed: passCount, total: total };
		}

		// ==========================
		// DOM tests
		// ==========================
		function testDOM() {
			logInfo("Running DOM tests...");
			var passCount = 0;
			var total = 0;
			function t(name, cond, detail) { total++; if (assert(name, cond, detail)) passCount++; }

			var el = document.getElementById("js-log");
			t("getElementById", !!el, "found #js-log");

			var made = document.createElement("div");
			made.textContent = "dom-probe";
			made.setAttribute("data-test", "yes");
			t("createElement + textContent", made.textContent === "dom-probe", made.textContent);
			t("setAttribute/getAttribute", made.getAttribute("data-test") === "yes", made.getAttribute("data-test"));

			made.className = "probe-class";
			t("className set", made.className === "probe-class", made.className);

			var parent = document.createElement("div");
			var child = document.createElement("span");
			child.textContent = "child";
			parent.appendChild(child);
			t("appendChild", parent.children && parent.children.length === 1, "children=" + (parent.children ? parent.children.length : "n/a"));
			t("querySelector", parent.querySelector("span") === child, "found span child");

			parent.removeChild(child);
			t("removeChild", parent.children.length === 0, "children after remove=" + parent.children.length);

			logInfo("DOM tests done: " + passCount + "/" + total + " passed.");
			return { passed: passCount, total: total };
		}

		// ==========================
		// Event test
		// ==========================
		function testEvents() {
			logInfo("Running event tests...");
			var passCount = 0;
			var total = 0;
			function t(name, cond, detail) { total++; if (assert(name, cond, detail)) passCount++; }

			var btn = document.createElement("button");
			var clicked = 0;
			btn.addEventListener("click", function () { clicked++; });
			// Simulate click
			if (typeof btn.click === "function") {
				btn.click();
				t("click() triggers listener", clicked === 1, "clicked=" + clicked);
			} else {
				// Fallback: dispatchEvent if available
				try {
					var ev = document.createEvent("MouseEvents");
					ev.initEvent("click", true, true);
					btn.dispatchEvent(ev);
					t("dispatchEvent click triggers listener", clicked === 1, "clicked=" + clicked);
				} catch (e) {
					logFail("click dispatch not supported", String(e));
					total++;
				}
			}

			// Custom event-like property test via input event binding
			var input = document.createElement("input");
			var changed = false;
			input.addEventListener("input", function () { changed = true; });
			input.value = "x";
			// Manually dispatch input if possible
			try {
				var ev2 = document.createEvent("Event");
				ev2.initEvent("input", true, true);
				input.dispatchEvent(ev2);
				t("input event dispatch", changed === true, "changed=" + changed);
			} catch (e) {
				logInfo("input event dispatch not available (non-fatal): " + e);
			}

			logInfo("Event tests done: " + passCount + "/" + total + " passed.");
			return { passed: passCount, total: total };
		}

		// ==========================
		// Timer test
		// ==========================
		function testTimers() {
			logInfo("Running timer tests (async)...");
			var passCount = 0;
			var total = 0;
			function t(name, cond, detail) { total++; if (assert(name, cond, detail)) passCount++; }

			var start = Date.now();
			setTimeout(function () {
				var elapsed = Date.now() - start;
				t("setTimeout fires", true, "elapsed ~" + elapsed + "ms");
				logInfo("Timer tests done: " + passCount + "/" + total + " passed.");
			}, 50);

			var seq = [];
			setTimeout(function () { seq.push("b"); }, 20);
			setTimeout(function () { seq.push("a"); }, 0);
			setTimeout(function () {
				// Order may vary by engine; just report
				logInfo("Timer ordering observed: [" + seq.join(", ") + "] (engine-dependent)");
			}, 60);
		}

		function runAllTests() {
			clearUiLog();
			logInfo("=== Running all JS tests ===");
			logInfo("User agent: " + navigator.userAgent);
			var a = testCoreJS();
			var b = testDOM();
			var c = testEvents();
			testTimers(); // async
			var passed = a.passed + b.passed + c.passed;
			var total = a.total + b.total + c.total;
			logInfo("=== Sync tests summary: " + passed + "/" + total + " passed (timer async) ===");
			console.log("[SUMMARY] " + passed + "/" + total + " sync tests passed");
		}

		document.getElementById("run-all").addEventListener("click", runAllTests);
		document.getElementById("run-dom").addEventListener("click", function () { clearUiLog(); testDOM(); });
		document.getElementById("run-events").addEventListener("click", function () { clearUiLog(); testEvents(); });
		document.getElementById("run-timer").addEventListener("click", function () { clearUiLog(); testTimers(); });
		document.getElementById("clear-log").addEventListener("click", clearUiLog);

		// ==========================
		// Console TUI RPG
		// ==========================
		var rpgBtn = document.getElementById("rpg-btn");
		var rpgCmd = document.getElementById("rpg-cmd");
		var rpgStarted = false;
		var game = {
			name: "Hero",
			hp: 20,
			maxHp: 20,
			potions: 2,
			gold: 0,
			enemy: "Slime",
			enemyHp: 12,
			enemyMaxHp: 12,
			over: false
		};

		function rpgLog(msg) {
			console.log(msg);
		}

		function drawBar(label, current, max, width) {
			var filled = Math.round((current / max) * width);
			if (filled < 0) filled = 0;
			if (filled > width) filled = width;
			var bar = "";
			for (var i = 0; i < width; i++) {
				bar += (i < filled) ? "#" : "-";
			}
			return label + " [" + bar + "] " + current + "/" + max;
		}

		function spawnEnemy() {
			var enemies = [
				{ name: "Slime", hp: 12 },
				{ name: "Goblin", hp: 16 },
				{ name: "Skeleton", hp: 14 },
				{ name: "Wolf", hp: 10 },
				{ name: "Bat", hp: 8 }
			];
			var pick = enemies[Math.floor(Math.random() * enemies.length)];
			game.enemy = pick.name;
			game.enemyHp = pick.hp;
			game.enemyMaxHp = pick.hp;
			rpgLog("");
			rpgLog("A wild " + game.enemy + " appears!");
			rpgLog(drawBar(game.enemy + " HP", game.enemyHp, game.enemyMaxHp, 20));
		}

		function showStatus() {
			rpgLog("");
			rpgLog("+-----------------------------+");
			rpgLog("|         STATUS              |");
			rpgLog("+-----------------------------+");
			rpgLog("  Name:    " + game.name);
			rpgLog("  " + drawBar("HP    ", game.hp, game.maxHp, 20));
			rpgLog("  Potions: " + game.potions);
			rpgLog("  Gold:    " + game.gold);
			rpgLog("  Enemy:   " + game.enemy);
			rpgLog("  " + drawBar("Enemy ", game.enemyHp, game.enemyMaxHp, 20));
			rpgLog("+-----------------------------+");
		}

		function showHelp() {
			rpgLog("");
			rpgLog("Commands:");
			rpgLog("  help           - show this help");
			rpgLog("  status         - show player/enemy stats");
			rpgLog("  attack         - attack the enemy");
			rpgLog("  heal           - drink a potion (+8 HP)");
			rpgLog("  run            - try to escape");
			rpgLog("  name <value>   - set your name");
			rpgLog("  restart        - restart the game");
		}

		function enemyTurn() {
			if (game.enemyHp <= 0 || game.over) return;
			var damage = Math.floor(Math.random() * 4) + 2; // 2-5
			game.hp = Math.max(0, game.hp - damage);
			rpgLog(game.enemy + " hits you for " + damage + " damage!");
			rpgLog(drawBar("Your HP", game.hp, game.maxHp, 20));
			if (game.hp <= 0) {
				game.over = true;
				rpgLog("");
				rpgLog("#############################");
				rpgLog("#        GAME OVER          #");
				rpgLog("#############################");
				rpgLog("Type 'restart' to play again.");
			}
		}

		function startRPG() {
			rpgStarted = true;
			game.name = "Hero";
			game.hp = 20;
			game.maxHp = 20;
			game.potions = 2;
			game.gold = 0;
			game.over = false;
			rpgBtn.textContent = "Send";
			console.clear();
			rpgLog("=====================================");
			rpgLog("      MINI TUI RPG (console)         ");
			rpgLog("=====================================");
			rpgLog("Welcome, " + game.name + "!");
			rpgLog("This game is played through console logs.");
			rpgLog("Type a command in the input and press Enter or click Send.");
			showHelp();
			showStatus();
			spawnEnemy();
			rpgLog("");
			rpgLog("Your move. (try: attack)");
		}

		function handleRPG(raw) {
			var input = raw.trim();
			if (input === "") return;
			rpgLog("");
			rpgLog("> " + input);
			var lower = input.toLowerCase();

			if (lower === "restart") {
				startRPG();
				return;
			}
			if (game.over) {
				rpgLog("The game is over. Type 'restart' to play again.");
				return;
			}
			if (lower === "help") { showHelp(); return; }
			if (lower === "status") { showStatus(); return; }

			if (lower.indexOf("name ") === 0) {
				var newName = input.slice(5).trim();
				if (!newName) { rpgLog("Usage: name <your name>"); return; }
				game.name = newName;
				rpgLog("You are now known as " + game.name + ".");
				return;
			}

			if (lower === "attack") {
				var damage = Math.floor(Math.random() * 6) + 3; // 3-8
				game.enemyHp = Math.max(0, game.enemyHp - damage);
				rpgLog("You attack the " + game.enemy + " for " + damage + " damage!");
				rpgLog(drawBar(game.enemy + " HP", game.enemyHp, game.enemyMaxHp, 20));
				if (game.enemyHp <= 0) {
					var reward = Math.floor(Math.random() * 6) + 5;
					game.gold += reward;
					rpgLog("You defeated the " + game.enemy + "! +" + reward + " gold.");
					if (Math.random() < 0.4) {
						game.potions += 1;
						rpgLog("You found a potion!");
					}
					spawnEnemy();
					rpgLog("Your move.");
					return;
				}
				enemyTurn();
				return;
			}

			if (lower === "heal") {
				if (game.potions <= 0) { rpgLog("No potions left."); return; }
				if (game.hp === game.maxHp) { rpgLog("HP is already full."); return; }
				game.potions -= 1;
				var healed = Math.min(8, game.maxHp - game.hp);
				game.hp += healed;
				rpgLog("You drink a potion and recover " + healed + " HP.");
				rpgLog(drawBar("Your HP", game.hp, game.maxHp, 20));
				enemyTurn();
				return;
			}

			if (lower === "run") {
				if (Math.random() < 0.5) {
					rpgLog("You got away safely!");
					spawnEnemy();
				} else {
					rpgLog("Could not escape!");
					enemyTurn();
				}
				return;
			}

			rpgLog("Unknown command: '" + input + "'. Type 'help'.");
		}

		function onRpgAction() {
			console.log("[RPG BUTTON CLICKED]");
			if (!rpgStarted) {
				startRPG();
				rpgCmd.focus();
				return;
			}
			var value = rpgCmd.value;
			rpgCmd.value = "";
			handleRPG(value);
			rpgCmd.focus();
		}

		rpgBtn.addEventListener("click", onRpgAction);
		rpgCmd.addEventListener("keydown", function (e) {
			if (e.key === "Enter") {
				onRpgAction();
			}
		});

		// Initial console message
		console.log("Browser Engine Test Suite loaded. Click 'Run all JS tests' or 'Start RPG' on the page.");
