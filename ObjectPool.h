#pragma once

#include"Common.h"
using std::cout;
using std::endl;

#ifdef _WIN32
#include<Windows.h>
#else
#endif

template<class T>
class ObjectPool {
private:
	char* _memory = nullptr;			//指向内存块的指针
	void* _freelist = nullptr;			//自由链表，链接归还的空间
	size_t _remanentBytes = 0;			//大内存块在切分过程中的剩余字节
	static const size_t CHUNK_SIZE = 128 * 1024;

public:
	T* New() {
		T* obj = nullptr;			//obj是要返回内存入口
		if (_freelist) {			//优先从自由链表中分配
			void* next = *(void**)_freelist;//获取_freelist指向内存的前四个字节（这四个字节记录着下一块的地址）
			obj = (T*)_freelist;	//获取第一块
			_freelist = next;		//指针向后移动
		}
		else {
			if (_remanentBytes < sizeof(T)) {		//自由链表空且剩下的内存不够分配
				_remanentBytes = 128 * 1024;		//开128K空间
				_memory = (char*)SystemAlloc(_remanentBytes>>13);//这里直接修改_memory可能会产生内部碎片，要等到整个进程结束才回自动回收
				if (_memory == nullptr)
					throw std::bad_alloc();
			}
			obj = (T*)_memory;
			size_t objSize = sizeof(T) < sizeof(void*) ? sizeof(void*) : sizeof(T);//T类型不足一个指针大小则指定为指针大小
			_memory += objSize;				//指针后移
			_remanentBytes -= objSize;		//剩余内存减少
		}
		new(obj)T;					//通过定位new调用构造函数
		return obj;
	}

	void Delete(T* obj) {
		if (obj == nullptr) return;
		// 调用析构函数
		obj->~T();
		// 将对象加入空闲链表
		*(void**)obj = _freelist;
		_freelist = obj;
	}
	std::mutex _poolMtx;
};