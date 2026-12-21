using System.Runtime.InteropServices;

namespace HimiiEngine
{
    /// <summary>用户操作改变值后触发通知，脚本赋值不会重复触发。</summary>
    public abstract class ValueControl : Component
    {
        private static readonly Dictionary<ulong, Action?> Listeners = new();

        public bool Interactable
        {
            get => InternalCalls.Control_GetInteractable(Entity.ID) != 0;
            set => InternalCalls.Control_SetInteractable(Entity.ID, (byte)(value ? 1 : 0));
        }

        public event Action OnValueChanged
        {
            add
            {
                Listeners.TryGetValue(Entity.ID, out var current);
                Listeners[Entity.ID] = current + value;
            }
            remove
            {
                if (!Listeners.TryGetValue(Entity.ID, out var current)) return;
                current -= value;
                if (current == null) Listeners.Remove(Entity.ID);
                else Listeners[Entity.ID] = current;
            }
        }

        internal static void Dispatch(ulong identifier)
        {
            if (Listeners.TryGetValue(identifier, out var listeners)) listeners?.Invoke();
        }

        internal static void Clear(ulong identifier) => Listeners.Remove(identifier);
        internal static void ClearAll() => Listeners.Clear();
    }

    public sealed class Toggle : ValueControl
    {
        public bool IsOn
        {
            get => InternalCalls.Toggle_Get(Entity.ID) != 0;
            set => InternalCalls.Toggle_Set(Entity.ID, (byte)(value ? 1 : 0));
        }
    }

    public sealed class Slider : ValueControl
    {
        public float Value
        {
            get => InternalCalls.Slider_Get(Entity.ID);
            set => InternalCalls.Slider_Set(Entity.ID, value);
        }
    }

    public sealed class InputField : ValueControl
    {
        public string Text
        {
            get => Marshal.PtrToStringUTF8(InternalCalls.InputField_Get(Entity.ID)) ?? string.Empty;
            set
            {
                IntPtr buffer = Marshal.StringToCoTaskMemUTF8(value ?? string.Empty);
                try { InternalCalls.InputField_Set(Entity.ID, buffer); }
                finally { Marshal.FreeCoTaskMem(buffer); }
            }
        }
    }

    public sealed class Dropdown : ValueControl
    {
        public int SelectedIndex
        {
            get => InternalCalls.Dropdown_Get(Entity.ID);
            set => InternalCalls.Dropdown_Set(Entity.ID, value);
        }
    }

    public sealed class ScrollView : ValueControl
    {
        public float Offset
        {
            get => InternalCalls.ScrollView_Get(Entity.ID);
            set => InternalCalls.ScrollView_Set(Entity.ID, value);
        }
    }
}
