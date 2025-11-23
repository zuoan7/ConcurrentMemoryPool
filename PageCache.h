#pragma once
#include"Common.h"
class PageCache {
public:
	static PageCache* GetInstance() {
		return	&_sInst;
	}
	Span* NewSpan(size_t size);			//pc从_spanLists中拿出一个k页span
	Span* MapObjectToSpan(void* obj);	//通过页地址找到span
	void ReleaseSpanToPageCache(Span* span);		//管理cc还回来的span

	std::mutex _pageMutex;
private:
	SpanList _spanLists[PAGE_NUM];

	//std::unordered_map<PageID, Span*>_idSpanMap;
	TCMalloc_PageMap1<32 - PAGE_SHIFT> _idSpanMap;

	ObjectPool<Span> _spanPool;
private:
	PageCache() {}
	PageCache(const PageCache& pc) = delete;
	PageCache& operator=(const PageCache& pc) = delete;
	static PageCache _sInst;

};