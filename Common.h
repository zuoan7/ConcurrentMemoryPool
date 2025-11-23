#pragma once
#include <iostream>
#include<vector>
#include<cassert>
#include<thread>
#include<mutex>

#define NOMINMAX
#ifdef _WIN32
#include<Windows.h>
#endif


using std::vector;
using std::cout;
using std::endl;
typedef size_t PageID;
static const size_t FREE_LIST_NUM = 208;	//哈希桶中自由链表的个数
static const size_t MAX_BYTES = 256 * 1024;	//ThreadCache单次申请的最大字节数
static const size_t PAGE_NUM = 129;			//Span的最大管理页数
static const size_t PAGE_SHIFT = 13;	//一页多少位，这里一页8KB就是13位

inline static void* SystemAlloc(size_t kpage) {
#ifdef _WIN32
	void* ptr = VirtualAlloc(0, kpage << PAGE_SHIFT, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);//第二个参数表示分配多少内存，kpage是页数，这里定义一页大小为8KB
#else
#endif
	if (ptr == nullptr)
		throw std::bad_alloc();
	return ptr;
}
inline static void SystemFree(void* ptr)
{
#ifdef _WIN32
	VirtualFree(ptr, 0, MEM_RELEASE);
#else
	// sbrk unmmap等
#endif
}

static void*& ObjNext(void* obj) {
	return*(void**)obj;
}

class SizeClass {
	// 线程申请size的对齐规则：整体控制在最多10%左右的内碎片浪费
	//	size范围				对齐数				对应哈希桶下标范围
	 // [1,128]					8B 对齐      		freelist[0,16)
	 // [128+1,1024]			16B 对齐  			freelist[16,72)
	 // [1024+1,8*1024]			128B 对齐  			freelist[72,128)
	 // [8*1024+1,64*1024]		1024B 对齐    		freelist[128,184)
	 // [64*1024+1,256*1024]	8*1024B 对齐  		freelist[184,208)

	//// 计算每个分区对应的对齐后的字节数(普通写法)
	//static size_t _RoundUp(size_t size, size_t alignNum)
	//{									// alignNum是size对应分区的对齐数
	//	size_t res = 0;
	//	if (size % alignNum != 0)
	//	{ // 有余数，要多给一个对齐，比如size = 3，这里就是(3 / 8 + 1) * 8 = 8
	//		res = (size / alignNum + 1) * alignNum;
	//	}
	//	else
	//	{ // 没有余数，本身就能对齐，比如size = 8
	//		res = size;
	//	}

	//	return res;
	//}

public:
	static size_t NumMovePage(size_t size) {			//申请size大小最多可以分配多少页（受MAX_BYTES制约）
		size_t num = NumMoveSize(size);
		size_t npage = num * size;
		npage >>= PAGE_SHIFT;
		if (npage == 0)
			npage = 1;
		return npage;
	}
	static size_t NumMoveSize(size_t size) {		//申请size大小的块，最多可以分配多少块（受MAX_BYTES制约）
		assert(size > 0);
		int num = MAX_BYTES / size;
		if (num > 512)num = 512;
		else if (num < 2)num = 2;
		return num;
	}
	//输入大小size按约定对齐
	static size_t RoundUp(size_t size) {
		if (size <= 128)
			return _RoundUp(size, 8);
		else if (size <= 1024)
			return _RoundUp(size, 16);
		else if (size <= 8 * 1024)
			return _RoundUp(size, 128);
		else if (size <= 64 * 1024)
			return _RoundUp(size, 1024);
		else if (size <= 256 * 1024)
			return _RoundUp(size, 8 * 1024);
		else {
			return _RoundUp(size, 1 << PAGE_SHIFT);
		}

	}
	//求哈希桶中的索引
	static inline size_t Index(size_t size)
	{
		assert(size <= MAX_BYTES);

		// 每个区间有多少个链
		static int group_array[4] = { 16, 56, 56, 56 };
		if (size <= 128)
		{ // [1,128] 8B -->8B就是2^3B，对应二进制位为3位
			return _Index(size, 3); // 3是指对齐数的二进制位位数，这里8B就是2^3B，所以就是3
		}
		else if (size <= 1024)
		{ // [128+1,1024] 16B -->4位
			return _Index(size - 128, 4) + group_array[0];
		}
		else if (size <= 8 * 1024)
		{ // [1024+1,8*1024] 128B -->7位
			return _Index(size - 1024, 7) + group_array[1] + group_array[0];
		}
		else if (size <= 64 * 1024)
		{ // [8*1024+1,64*1024] 1024B -->10位
			return _Index(size - 8 * 1024, 10) + group_array[2] + group_array[1]
				+ group_array[0];
		}
		else if (size <= 256 * 1024)
		{ // [64*1024+1,256*1024] 8 * 1024B  -->13位
			return _Index(size - 64 * 1024, PAGE_SHIFT) + group_array[3] +
				group_array[2] + group_array[1] + group_array[0];
		}
		else
		{
			assert(false);
		}
		return -1;
	}// 计算映射的哪一个自由链表桶// 求size对应在哈希表中的下标
	static size_t _RoundUp(size_t size, size_t alignNum) {
		return (size + alignNum - 1) & ~(alignNum - 1);		//对齐数一定是2的幂，采用位运算，把对齐位后面的位都清空。
															//按8字节对齐，1000->0111异或原来的size。size+alignNum-1是为了向上对齐
	}
	static inline size_t _Index(size_t size, size_t align_shift)
	{							/*这里align_shift是指对齐数的二进制位数。比如size为2的时候对齐数
								为8，8就是2^3，所以此时align_shift就是3*/
		return ((size + (1 << align_shift) - 1) >> align_shift) - 1;//size加上的东西是为了向上取整，右移是除当前对齐数，-1是因为左闭右开
		//这里_Index计算的是当前size所在区域的第几个下标，所以Index的返回值需要加上前面所有区域的哈希桶的个数
	}
};

#include"ObjectPool.h"				//这里头文件要放到这，不然上面的函数ObjectPool中没有，就会报错
#include"PageMap.h"

struct Span {	//以页为单位的结构体
	PageID _pageID = 0;			//页号
	size_t _n = 0;				//页的数量
	size_t _objSize = 0;			//span管理页被切成多大

	void* _freeList = nullptr;//每个span下面挂的小块空间的头结点
	size_t _usecount = 0;		//已经分配出去多少块空间

	Span* _prev = nullptr;
	Span* _next = nullptr;

	bool _isUse = false;
};
class SpanList {
public:
	SpanList() {
		_head = new Span;
		_head->_prev = _head;
		_head->_next = _head;
	}
	void Insert(Span* pos, Span* ptr) {//在pos前面插入ptr;
		assert(pos);
		assert(ptr);
		ptr->_prev = pos->_prev;
		pos->_prev->_next = ptr;
		pos->_prev = ptr;
		ptr->_next = pos;
	}
	void Erase(Span* pos) {
		assert(pos);
		assert(pos != _head);
		pos->_prev->_next = pos->_next;
		pos->_next->_prev = pos->_prev;
		//回收相关逻辑
	}
	Span* Begin() {
		return _head->_next;
	}
	Span* End() {
		return _head;
	}
	void PushFront(Span* span) {
		Insert(Begin(), span);
	}
	bool Empty() {
		return _head == _head->_next;
	}
	Span* PopFront() {
		Span* front = _head->_next;		//先获取到_head后面的第一个span
		Erase(front);					//删除掉这个span
		return front;					//返回原来的第一个span
	}
	std::mutex _mtx;
private:
	Span* _head = nullptr;
	
};
class FreeList {
public:
	size_t Size() {
		return _size;
	}
	void PushRange(void* start, void* end, size_t size) {
		ObjNext(end) = _freeList;
		_freeList = start;
		_size += size;
	}
	void PopRange(void*& start, void*& end, size_t n) {		//删除n块，并以start到end的范围返回给cc
		assert(n <= _size);		//删除块数不超过_size

		start = end = _freeList;
		for (int i = 0; i < n - 1; i++) {
			end = ObjNext(end);
		}
		_freeList = ObjNext(end);
		ObjNext(end) = nullptr;
		_size -= n;
	}
	void Push(void* obj) {
		assert(obj);
		ObjNext(obj) = _freeList;
		_freeList = obj;
		_size++;
	}
	void* Pop() {
		assert(_freeList);
		void* obj = _freeList;
		_freeList = ObjNext(obj);
		_size--;
		return obj;
	}
	bool Empty() {
		return _freeList == nullptr;
	}
	size_t& MaxSize() {
		return _maxSize;
	}
private:
	void* _freeList = nullptr;
	size_t _maxSize = 1;		//当前自由链表申请未达到上限时，能申请的最大块空间是多少，初始值为1表示第一次申请给1块
	size_t _size = 0;			//当前自由链表有多少空间
};


/*
要改进的点
1.线程内存的回收要求_freeList的size>=MaxSize,如果归还后剩余块小于MaxSize则会造成内存泄漏
解决：在线程任务结束以后，专门调用一个接口释放ThreadCache中的全部空间
2.一层基数树只能用于32位环境。如果用查找哈希表则要加锁，效率低。为了不加锁引入基数树，但是64位下地址范围太大，基数树占用内存太多
解决：
3.PageCache在合并span的时候没有清理原来哈希表/基数树中的记录？（也许后面不会直接访问到这些span）
*/
