#pragma once

#include "common.h"

#include <list>

namespace Gyros {

	struct Event {
		DWORD type;
		BYTE payload[16];
	};

	typedef bool (*EventHandler)(Event&);

	class EventDispatcher {
	private:
		std::list<EventHandler> m_handlers;

	public:
		bool HandleEvent(Event&);
		void PushHandlerFront(EventHandler);
		void PushHandlerBack(EventHandler);
	};
}