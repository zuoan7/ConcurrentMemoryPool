#include"CentralCache.h"
#include"ThreadCache.h"
void* ThreadCache::Allocate(size_t size) {
	assert(size <= MAX_BYTES);
	size_t alignSize = SizeClass::RoundUp(size);//根据size计算对齐大小
	size_t index = SizeClass::Index(size);		//根据size找到空闲链表索引

	if (!_freeLists[index].Empty()) {			//先去空闲链表找
		return _freeLists[index].Pop();
	}
	else {										//没找到则向中心缓存申请
		return FetchFromCentralCache(index, alignSize);
	}
}
void ThreadCache::Deallocate(void* obj, size_t size) {
	assert(obj);
	assert(size <= MAX_BYTES);

	size_t index = SizeClass::Index(size);
	_freeLists[index].Push(obj);		//归还的块直接放到空闲链表

	//当前桶中块数大于等于单次申请的块数时归还
	if (_freeLists[index].Size() >= _freeLists[index].MaxSize()) {
		ListTooLong(_freeLists[index],size);
	}
}
void* ThreadCache::FetchFromCentralCache(size_t index, size_t alignSize) {
#ifdef WIN32
	//通过MaxSize和NumMoveSize来控制当前给tc提供多少块大小为alignSize大小的空间
	size_t batchNum = std::min(_freeLists[index].MaxSize(), SizeClass::NumMoveSize(alignSize));
	/*MaxSize表示index位置的自由链表单次申请未达到上限时，能够申请的最大块空间是多少
	NumMoveSize表示tc单次向cc申请alignSize大小的空间块的最多块数是多少*/
#else
#endif

	if (batchNum == _freeLists[index].MaxSize()) {
		_freeLists[index].MaxSize()++;//如果没达到上限，下次申请多给一块
	}
	void* start = nullptr;
	void* end = nullptr;
	size_t actuNum = CentralCache::GetInstance()->FetchRangeObj(start, end, batchNum, alignSize);//从中心缓存获取batchNum块（剩余块小于batchNum则返回相应数）
	if (actuNum == 1) {					//只从中心缓存得到一块，直接返回即可
		assert(start == end);
			return start;
	}
	else {								//把第一块摘下来返回，剩下的块放入空闲链表
		_freeLists[index].PushRange(ObjNext(start), end,actuNum-1);
		return start;
	}
}
void ThreadCache::ListTooLong(FreeList& list, size_t size) {
	void* start = nullptr;
	void* end = nullptr;

	list.PopRange(start, end, list.MaxSize());	//获取MaxSize块空间
	
	CentralCache::GetInstance()->ReleaseListToSpans(start, size);	//归还空间
}