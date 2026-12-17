// ESP32 (esp-box-emu) thread implementation for The Force Engine (FreeRTOS).
#include <TFE_System/system.h>
#include <TFE_System/Threads/thread.h>
#include "esp_platform.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <esp_heap_caps.h>
#include <sdkconfig.h>

#if defined(EMU_SDK_CORE_BUILD)
// An emulator-SDK core: the engine's threads are the SDK's tasks (suspend /
// resume / join), the stacks where the firmware build has them.
#include "emu/sdk.hpp"

#if CONFIG_IDF_TARGET_ESP32P4
#define TFE_THREAD_STACK_KIND emu::sdk::memory::Kind::Psram
#else
#define TFE_THREAD_STACK_KIND emu::sdk::memory::Kind::Internal
#endif

class ThreadEsp : public Thread
{
public:
	ThreadEsp(const char* name, ThreadFunc func, void* userData) : Thread(name, func, userData) {}
	virtual ~ThreadEsp() { ThreadEsp::waitOnExit(); }

	virtual bool run()
	{
		if (m_isRunning) { return true; }
		reap(); // a previous run that finished on its own
		m_isRunning = true;
		// (core 1, alongside the audio task; FreeRTOS priority 8 as the firmware
		// build has it: the SDK's priorities are relative to the caller's)
		const int32_t priority = 8 - int32_t(uxTaskPriorityGet(nullptr));
		m_task = emu::sdk::task::start(m_name, threadEntry, this, 8 * 1024, priority, 1, TFE_THREAD_STACK_KIND);
		if (!m_task)
		{
			m_isRunning = false;
			TFE_System::logWrite(LOG_ERROR, "Thread", "Cannot create thread '%s'.", m_name);
			return false;
		}
		return true;
	}
	virtual void pause()
	{
		if (m_task && m_isRunning && !m_isPaused)
		{
			emu::sdk::task::suspend(m_task);
			m_isPaused = true;
		}
	}
	virtual void resume()
	{
		if (m_task && m_isRunning && m_isPaused)
		{
			emu::sdk::task::resume(m_task);
			m_isPaused = false;
		}
	}
	virtual void waitOnExit()
	{
		if (m_task && m_isRunning && m_isPaused) { resume(); }
		reap();
		m_isRunning = false;
	}

protected:
	static void threadEntry(void* arg)
	{
		ThreadEsp* thread = (ThreadEsp*)arg;
		{
			// Engine threads allocate from the 4MB ROM block like the game task.
			TFE_Memory::DfAllocScope allocScope;
			thread->m_func(thread->m_userData);
		}
		thread->m_isRunning = false;
	}
	void reap()
	{
		if (m_task)
		{
			emu::sdk::task::join(m_task);
			m_task = nullptr;
		}
	}

	emu::sdk::task::Task* m_task = nullptr;
};

#else
// Where the engine threads' stacks live. On the ESP32-P4 (the Tab5) in PSRAM:
// its internal heap also hands out the LP SRAM once the HP SRAM is fragmented
// (CONFIG_ESP_SYSTEM_ALLOW_RTC_FAST_MEM_AS_HEAP), and a stack there runs code
// several times slower; cached PSRAM is as fast as the HP SRAM. Elsewhere in
// internal RAM, as before (PSRAM is much slower on the S3, and a task with a
// PSRAM stack must not read files from flash there).
#if CONFIG_IDF_TARGET_ESP32P4
#define TFE_THREAD_STACK_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#else
#define TFE_THREAD_STACK_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
#endif

class ThreadEsp : public Thread
{
public:
	ThreadEsp(const char* name, ThreadFunc func, void* userData);
	virtual ~ThreadEsp();

	virtual bool run();
	virtual void pause();
	virtual void resume();
	virtual void waitOnExit(void);

	ThreadFunc getFunc() const { return m_func; }
	void* getUserData() const { return m_userData; }

protected:
	static void threadEntry(void* arg);
	void reap(); // free a finished (parked) thread's task

	TaskHandle_t m_task = nullptr;
	SemaphoreHandle_t m_done = nullptr;
};

ThreadEsp::ThreadEsp(const char* name, ThreadFunc func, void* userData)
	: Thread(name, func, userData), m_done(xSemaphoreCreateBinary())
{
}

ThreadEsp::~ThreadEsp()
{
	// qualified call: a destructor must not dispatch virtually. Also when the
	// thread already finished: its task is parked until it is freed here.
	ThreadEsp::waitOnExit();
	if (m_done)
	{
		vSemaphoreDelete(m_done);
		m_done = nullptr;
	}
}

void ThreadEsp::threadEntry(void* arg)
{
	ThreadEsp* thread = (ThreadEsp*)arg;
	{
		// Engine threads allocate from the 4MB ROM block like the game task.
		TFE_Memory::DfAllocScope allocScope;
		thread->getFunc()(thread->getUserData());
	}
	thread->m_isRunning = false;
	xSemaphoreGive(thread->m_done);
	// A task whose stack was allocated with caps cannot delete itself: park,
	// and whoever waits on the thread (waitOnExit) frees it.
	vTaskSuspend(nullptr);
}

void ThreadEsp::reap()
{
	if (!m_task) { return; }
	xSemaphoreTake(m_done, portMAX_DELAY);
	// m_done is given just before the task parks: wait for the park itself
	while (eTaskGetState(m_task) != eSuspended) { vTaskDelay(1); }
	vTaskDeleteWithCaps(m_task);
	m_task = nullptr;
}

bool ThreadEsp::run(void)
{
	if (m_isRunning) { return true; }
	reap(); // a previous run that finished on its own
	m_isRunning = true;
	// Engine threads (the MIDI/iMuse update thread) run on core 1 alongside the audio task,
	// leaving core 0 to the game and display.
	BaseType_t ok = xTaskCreatePinnedToCoreWithCaps(threadEntry, m_name, 8 * 1024, this, 8, &m_task, 1,
	                                                TFE_THREAD_STACK_CAPS);
	if (ok != pdPASS)
	{
		m_isRunning = false;
		m_task = nullptr;
		TFE_System::logWrite(LOG_ERROR, "Thread", "Cannot create thread '%s'.", m_name);
		return false;
	}
	return true;
}

void ThreadEsp::pause(void)
{
	if (m_task && m_isRunning && !m_isPaused)
	{
		vTaskSuspend(m_task);
		m_isPaused = true;
	}
}

void ThreadEsp::resume(void)
{
	if (m_task && m_isRunning && m_isPaused)
	{
		vTaskResume(m_task);
		m_isPaused = false;
	}
}

void ThreadEsp::waitOnExit(void)
{
	if (m_task && m_isRunning && m_isPaused) { resume(); }
	reap();
	m_isRunning = false;
}

#endif // EMU_SDK_CORE_BUILD

//factory
Thread* Thread::create(const char* name, ThreadFunc func, void* userData)
{
	return new ThreadEsp(name, func, userData);
}
