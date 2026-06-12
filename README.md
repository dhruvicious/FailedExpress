# The time i tried to replicate Express for C++ (god knows why) and failed miserably

Welcome to **expressCpp**, a monument to my own hubris and a warning to future generations. This is a highly flawed attempt to copy the JS-centric, asynchronous, single-threaded, closure-heavy architecture of Express.js into the type-safe, multi-threaded, memory-managed world of C++17. 

To be absolutely clear: **the "genius" of this codebase begins and ends strictly with the example sandbox I have managed to create.** It is completely unsuitable for any other purpose in the known universe. Furthermore, please do not judge me for the code in [example.cpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/example.cpp) — it is pure AI slop because I was incredibly tired when I wrote/generated it.

Here is a detailed post-mortem of my spectacular coding failure.

---

## 1. The Routing Hallucination (Regex vs. Radix Mismatch)

* **Where my genius resides:** [include/layer.hpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/include/layer.hpp), [lib/layer.cpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/lib/layer.cpp), [lib/router.cpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/lib/router.cpp)
* **How I messed up:** 
  I spent hours writing `compilePath()` in [Layer::compilePath()](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/lib/layer.cpp#L18) to compile a heavy `std::regex` from path patterns. However, my routing dispatcher in [Router::handle()](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/lib/router.cpp#L197) routes requests using a completely separate segment-based Radix tree traversal. The regex-matching function `Layer::match()` is **never actually called**.
* **The self-own:**
  1. **CPU Warming:** My server compiles expensive regex objects on start-up just to throw them away. I am literally paying to warm my room using CPU cycles.
  2. **Silently Broken Routes:** If you write a route with optional segments (like `/ab?cd`) or wildcards, it compiles happily, but at runtime, the Radix tree ignores it and gives you a `404 Not Found`. My router doesn't route; it just disappoints.

---

## 2. Use-After-Free: My Signature Move

* **Where my genius resides:** [include/server.hpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/include/server.hpp), [include/file_sender.tpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/include/file_sender.tpp)
* **How I messed up:** 
  `uWebSockets` runs a strict, single-threaded event loop. Naturally, I decided to handle file sending asynchronously by offloading disk reads to a custom [ThreadPool](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/include/utils/thread_pool.hpp) and deferring writes back to the event loop. 
  
  However, if a client gets tired of waiting and disconnects, `uWS` deletes the underlying connection context. My deferred thread pool lambda doesn't know this and eagerly attempts to dereference the now-deleted raw `res` pointer.
* **The self-own:**
  I basically built a server that commits suicide (Segfault / Use-After-Free) whenever a client closes a tab during a file transfer. My error handling strategy is letting the OS crash the process.

---

## 3. "Concurrency? Just ignore it."

* **Where my genius resides:** [lib/router.cpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/lib/router.cpp#L197-L392)
* **How I messed up:**
  In JS, callbacks are handled natively by the event loop. Since C++ lacks standard closures and I was afraid of stack overflows from deep middleware recursion, I wrote a synchronous `while` loop to run the middleware chain. 
  
  If a developer actually tries to make a database call or do anything asynchronous inside a middleware, the loop exits. When the async callback eventually runs and invokes `next()`, it executes subsequent routes on a background thread.
* **The self-own:**
  Because I wrote **zero mutex locks** or thread guards in the request/response pipeline, async callbacks trigger immediate data races. Even worse, since `Request& req` and `Response& res` are passed by reference, the async threads are dereferencing stack frames that have already been deallocated. I created a time bomb.

---

## 4. Buffering the Universe (No True Streaming)

* **Where my genius resides:** [lib/response.cpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/lib/response.cpp)
* **How I messed up:**
  I wanted `res.send()` and `res.json()` to feel like Express.js. But because I couldn't figure out chunked streams, I made the response buffer the entire output in memory: `body += chunk`.
* **The self-own:**
  If you try to serve large payloads, my framework will eat up your RAM, compute the `Content-Length`, and dump it in one giant block. Dynamic streaming of video, audio, or live data is an impossible dream. Memory efficiency? Never heard of it.

---

## 5. Infinite Memory Leak Loop

* **Where my genius resides:** [include/server.hpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/include/server.hpp), [lib/response.cpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/lib/response.cpp)
* **How I messed up:**
  To make the callbacks work, the [Response](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/include/response.hpp) object stores callbacks like `_sendData` using `std::function`. These lambda callbacks capture shared pointers to `Request` and `Response` objects.
* **The self-own:**
  If a route handler has an error, crashes, or forgets to call `next()`, the response never ends. The `std::function` callbacks never get reset, resulting in a perfect circular reference loop. The memory is leaked forever. My server is basically a black hole for RAM.

---

## 6. mechanical Disk-blocking Templates

* **Where my genius resides:** [include/utils/template_engine.hpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/include/utils/template_engine.hpp)
* **How I messed up:**
  Every time `res.render()` is called, the template engine wrapper opens the file system, reads the template, compiles it, and renders it **synchronously on the main loop thread**.
* **The self-own:**
  I took an ultra-fast event loop library (`uWebSockets`) and made it block on mechanical disk reads on every single HTML render. High concurrency? More like high latency.

---

## 7. Cryptography from the Stone Age

* **Where my genius resides:** [lib/response.cpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/lib/response.cpp#L76-L86)
* **How I messed up:**
  To implement signed cookies, I used raw SHA-1: `val = "s:" + val + "." + utils::sha1(val + secret);`.
* **The self-own:**
  I chose an algorithm that has been cryptographically broken and deprecated since before I started programming. Anyone with a GPU can forge my secure session cookies in minutes. 

---

## 8. "World-Class" Request Parsing & Magic Strings

* **Where my genius resides:** [lib/request.cpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/lib/request.cpp), [lib/utils.cpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/lib/utils.cpp)
* **How I messed up:**
  1. **Referer Panic:** Although my request headers map is case-insensitive, I was so paranoid about HTTP's famous "Referer" spelling typo that I manually check for `"referer"`, `"referrer"`, `"Referer"`, and `"Referrer"`. I implemented double case-insensitivity because I don't trust my own data structures.
  2. **IPv4.5 Validation:** My IP detection logic checks if all characters in the hostname are digits, periods, colons, or brackets. This means `"..."`, `"[:::]"`, and `"999.999.999.999"` are all recognized as perfectly valid client IP addresses. Security compliance teams would have a stroke.
  3. **The Magic ETag:** In `lib/utils.cpp`, if a response body is empty, I bypass the hashing algorithm entirely and return a hardcoded magic string `"0-2jmj7l5rSw0yVb/vlWAYkK/YBwk"`. I copied this string from a JS express repository, and I don't actually know what it means. If you change it, the server might cry.
* **The self-own:**
  I wrote a network utility suite that makes a mockery of DNS, IP specifications, and cryptography, all while checking for the word "referrer" four separate times.

---

## Running the Example Application & API Sandbox

If you are feeling brave, or just want to watch my code crash in real-time, you can run the interactive sandbox:

### 1. Build and Run
Ensure you have CMake and a C++17 compiler installed. Run the following commands from the project root:

```bash
# Configure and build the project
cmake -B build
cmake --build build

# Run the executable from the build folder (so relative paths resolve correctly)
cd build
./express_example
```

Once running, open **`http://localhost:8080/`** in your browser to interact with the frontend dashboard sandbox.

### 2. Sandbox API Endpoint Guide

Here is a summary of the routes defined in [example.cpp](file:///Users/bedhruvicious/Desktop/Projects/expressCpp/example.cpp):

* **`GET /`** - Serves the interactive, visual landing page dashboard (`public/index.html`) using static file serving.
* **`GET /welcome`** - Serves a basic plaintext greeting page.
* **`GET /users/:id`** - Demonstrates dynamic parameter extraction (e.g., `/users/42` returns `"You requested user ID: 42"`).
* **`POST /echo`** - Accepts a JSON body and echoes it back. Returns `{}` if the payload is empty or invalid.
* **`GET /api/data`** - Returns a hardcoded JSON verification response (`{"status": "success", "message": "ExpressCpp is running fast!"}`).
* **`GET /download`** - Triggers a browser download of `./test_download.txt` as `secret_payload.txt`.
* **`GET /api/v1/users`** - Demonstrates modular routers. Returns a list of users in JSON.
* **`POST /api/v1/users`** - Submits a mock user creation request, returning HTTP status code `201` and `"User created"`.
* **`GET /view/dashboard`** - Renders a server-side template dashboard using the Inja template engine.
* **`GET /view/profile`** - Renders a template-based user profile card using nested `nlohmann/json` data context.
* **`GET /view/table`** - Renders a template-based table grid with user directory info.

---

## Summary
C++ is a fantastic language for high-performance systems programming, but blindly mapping JavaScript's event-loop and closure semantics directly onto raw pointers without understanding memory lifetimes is a recipe for disaster. 

God knows why I threw 7 days down the drain trying this. In retrospect, my parsing calculator project [parseBasedCalc](file:///Users/bedhruvicious/Desktop/Projects/parseBasedCalc) was a much better demonstration of my actual coding prowess. Use a framework built by actual engineers (like `Drogon` or `Crow`) instead!

---

> [!NOTE]
> **A Final Confession:** This project started as a *"see, I have a high brain power"* showcase. It is now a comprehensive guide on how to **not** engineer a web framework. Rest assured, this code structure single-handedly guarantees that AI will never replace actual software engineers. There is a special place in programmer hell reserved for me, and I'm going to go rest there now.
