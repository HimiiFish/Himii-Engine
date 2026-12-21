#nullable enable

namespace HimiiEngine
{
    /// <summary>在当前运行场景中创建或取得界面。路径相对于项目资源目录。</summary>
    public static class UI
    {
        /// <summary>创建独立的隐藏实例。无效路径、Widget 或循环依赖返回空。</summary>
        public static UIInstance? Create(string path, int sortOrder = 0, bool modal = false)
            => Instantiate(path, sortOrder, false, modal);

        /// <summary>创建并立即显示一个独立实例。</summary>
        public static UIInstance? Show(string path, int sortOrder = 0, bool modal = false)
            => Instantiate(path, sortOrder, true, modal);

        private static UIInstance? Instantiate(string path, int sortOrder, bool visible, bool modal)
        {
            if (string.IsNullOrWhiteSpace(path) || path.Contains('\0'))
                return null;
            ulong root = InternalCalls.Screen_Create(path, sortOrder, (byte)(visible ? 1 : 0), (byte)(modal ? 1 : 0));
            return root == 0 ? null : new UIInstance(root);
        }

        /// <summary>按场景中挂载实体的名称查找现有界面。</summary>
        public static UIInstance? GetMounted(string ownerName)
            => string.IsNullOrEmpty(ownerName) ? null : GetMounted(Entity.Find(ownerName));

        /// <summary>返回指定场景实体上 UI Screen 组件的现有实例，不重复创建。</summary>
        public static UIInstance? GetMounted(Entity? owner)
        {
            ulong root = owner == null ? 0 : InternalCalls.Screen_Mounted(owner.ID);
            return root == 0 ? null : new UIInstance(root);
        }
    }

    /// <summary>界面实例与其运行场景同寿命，销毁后所有引用同时失效。</summary>
    public sealed class UIInstance
    {
        private readonly ulong root;
        internal UIInstance(ulong identifier) => root = identifier;

        /// <summary>实例是否仍然有效。</summary>
        public bool IsValid => InternalCalls.Screen_Read(root, out _, out _, out _) != 0;

        /// <summary>返回当前实例的画布根节点。</summary>
        public Entity? Root => IsValid ? new Entity(root) : null;

        /// <summary>仅在当前实例中按层级从浅到深查找首个同名控件。</summary>
        public Entity? Find(string name)
        {
            if (string.IsNullOrEmpty(name) || name.Contains('\0'))
                return null;
            ulong identifier = InternalCalls.Screen_Find(root, name);
            return identifier == 0 ? null : new Entity(identifier);
        }

        /// <summary>是否绘制并接收输入，隐藏时保留控件状态。</summary>
        public bool Visible => InternalCalls.Screen_Read(root, out _, out byte visible, out _) != 0 && visible != 0;

        /// <summary>排序值越大越靠前，同值时较晚创建的实例在前。</summary>
        public int SortOrder
        {
            get { InternalCalls.Screen_Read(root, out int order, out _, out _); return order; }
            set => Update(order: value);
        }

        /// <summary>显示时是否阻止指针事件传递给下层界面。</summary>
        public bool Modal
        {
            get => InternalCalls.Screen_Read(root, out _, out _, out byte modal) != 0 && modal != 0;
            set => Update(modal: value);
        }

        private bool Update(int? order = null, bool? visible = null, bool? modal = null)
        {
            if (InternalCalls.Screen_Read(root, out int currentOrder, out byte currentVisible, out byte currentModal) == 0)
                return false;
            return InternalCalls.Screen_Write(root, order ?? currentOrder,
                visible.HasValue ? (byte)(visible.Value ? 1 : 0) : currentVisible,
                modal.HasValue ? (byte)(modal.Value ? 1 : 0) : currentModal) != 0;
        }

        /// <summary>显示该实例，不重新加载资产。</summary>
        public bool Show() => Update(visible: true);
        /// <summary>隐藏该实例，保留其实体和脚本。</summary>
        public bool Hide() => Update(visible: false);
        /// <summary>立即使实例失效，在安全的更新时机释放实体和脚本。</summary>
        public bool Destroy() => InternalCalls.Screen_Destroy(root) != 0;
    }
}
