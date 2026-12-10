#include "Event.h"

namespace Gyros {

	bool EventDispatcher::HandleEvent(Event& event) {
		for (EventHandler handler : m_handlers) {
			if (handler(event))
				return true;
		}
		return false;
	}

	void EventDispatcher::PushHandlerFront(EventHandler handler) {
		if (handler)
			m_handlers.push_front(handler);
	}

	void EventDispatcher::PushHandlerBack(EventHandler handler) {
		if (handler)
			m_handlers.push_back(handler);
	}
}
